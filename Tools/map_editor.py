#!/usr/bin/env python3
"""Loom ASCII 방 템플릿 웹 맵 에디터 로컬 서버 및 검증기."""

from __future__ import annotations

import argparse
from collections import deque
from functools import partial
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import tempfile
from typing import Any
from urllib.parse import unquote, urlparse
import webbrowser

# 방 크기 규칙. Game/TopView/Dungeon.cpp 의 ParseRoomTemplate 과 같다: 가로·세로 모두 짝수, 기본 크기가 최소다
ROOM_MIN_WIDTH = 20
ROOM_MAX_WIDTH = 40
ROOM_MIN_HEIGHT = 10
ROOM_MAX_HEIGHT = 20
ROOM_SIZE_RULES = {
    "minWidth": ROOM_MIN_WIDTH,
    "maxWidth": ROOM_MAX_WIDTH,
    "minHeight": ROOM_MIN_HEIGHT,
    "maxHeight": ROOM_MAX_HEIGHT,
}
TILE_CATEGORIES = [
    {"id": "terrain", "label": "지형"},
    {"id": "gimmick", "label": "함정·기믹"},
    {"id": "entity", "label": "스폰·오브젝트"},
]
TILE_CATALOG = [
    {"char": ".", "name": "바닥", "category": "terrain", "key": "1", "color": "#26293c", "atlas": [0, 0], "solid": False, "important": False},
    {"char": "#", "name": "벽", "category": "terrain", "key": "2", "color": "#58607e", "atlas": [5, 0], "solid": True, "important": False},
    {"char": "O", "name": "기둥", "category": "terrain", "key": "3", "color": "#848fa8", "atlas": [6, 0], "solid": True, "important": False},
    {"char": "^", "name": "가시", "category": "gimmick", "key": "4", "color": "#d93848", "atlas": [13, 0], "solid": False, "important": False},
    {"char": "~", "name": "물", "category": "gimmick", "key": "9", "color": "#3a7bd5", "atlas": [7, 10], "solid": False, "important": False},
    {"char": "*", "name": "용암", "category": "gimmick", "key": "0", "color": "#e8642c", "atlas": [7, 11], "solid": False, "important": False},
    {"char": "u", "name": "항아리", "category": "gimmick", "key": None, "color": "#8c5230", "atlas": [0, 9], "solid": True, "important": False},
    {"char": "%", "name": "해골 더미", "category": "gimmick", "key": None, "color": "#c2c9d6", "atlas": [1, 9], "solid": True, "important": False},
    {"char": "@", "name": "시작", "category": "entity", "key": "5", "color": "#7ee8fa", "atlas": [0, 1], "solid": False, "important": True},
    {
        "char": "E",
        "name": "적 스폰",
        "category": "entity",
        "key": "6",
        "color": "#5ec96e",
        "atlas": [15, 0],
        "overlay": [0, 2, 16, 16, 0.85, 0],
        "solid": False,
        "important": True,
    },
    {
        "char": "B",
        "name": "보스",
        "category": "entity",
        "key": "7",
        "color": "#a84ec9",
        "atlas": [15, 0],
        "overlay": [0, 5, 32, 32, 0.85, 0],
        "solid": False,
        "important": True,
    },
    {
        "char": "P",
        "name": "받침대",
        "category": "entity",
        "key": "8",
        "color": "#f5d451",
        "atlas": [14, 0],
        "overlay": [0, 7, 16, 16, 0.9, -4],
        "solid": False,
        "important": True,
    },
    {
        "char": "N",
        "name": "상인",
        "category": "entity",
        "key": None,
        "color": "#4fd1b5",
        "atlas": [0, 0],
        "overlay": [0, 8, 16, 16, 1.0, -4],
        "solid": False,
        "important": True,
    },
    {
        "char": "$",
        "name": "상점 진열대",
        "category": "entity",
        "key": None,
        "color": "#e89a3c",
        "atlas": [4, 8],
        "solid": False,
        "important": True,
    },
]
VALID_CHARS = frozenset(t["char"] for t in TILE_CATALOG)
SOLID_CHARS = frozenset(t["char"] for t in TILE_CATALOG if t.get("solid"))
IMPORTANT_CHARS = frozenset(t["char"] for t in TILE_CATALOG if t.get("important"))
ROOM_PREFIXES = ("start", "combat", "treasure", "boss", "shop")
# 상점 방의 진열대 '$' 개수 범위(상인 'N' 은 정확히 1개)
SHOP_SHELF_MIN = 1
SHOP_SHELF_MAX = 3
# 유형 접두사 앞에 붙어 그 층 전용 방으로 만드는 층 접두사
FLOOR_PREFIXES = ("f2_", "f3_")


def door_entry_tiles(width: int, height: int) -> tuple[tuple[int, int], ...]:
    """상/하/좌/우 중앙 2타일 문 바로 안쪽 통로 칸. 게임의 IsDoorEntryTile 과 같다."""
    dx0, dx1 = width // 2 - 1, width // 2
    dy0, dy1 = height // 2 - 1, height // 2
    return (
        (dx0, 1),
        (dx1, 1),
        (dx0, height - 2),
        (dx1, height - 2),
        (1, dy0),
        (1, dy1),
        (width - 2, dy0),
        (width - 2, dy1),
    )
SAFE_FILENAME_RE = re.compile(r"^[A-Za-z0-9_.-]+$")


def is_safe_room_filename(filename: str) -> bool:
    """단일 .txt 파일명이며 경로 탈출 문자가 없는지 검사한다."""
    if not filename or "/" in filename or "\\" in filename or ".." in filename:
        return False
    if not filename.lower().endswith(".txt"):
        return False
    return bool(SAFE_FILENAME_RE.match(filename))


def classify_room_type(filename: str) -> str | None:
    """파일명 접두사로 방 유형(start/combat/treasure/boss/shop)을 판별한다. 층 접두사(f2_/f3_)는 건너뛴다."""
    lower = Path(filename).name.lower()
    for floor_prefix in FLOOR_PREFIXES:
        if lower.startswith(floor_prefix):
            lower = lower[len(floor_prefix) :]
            break
    for prefix in ROOM_PREFIXES:
        if lower.startswith(prefix):
            return prefix
    return None


def normalize_room_lines(text: str) -> list[str]:
    """Game/TopView/Dungeon.cpp와 동일하게 줄바꿈을 정규화하고 끝 빈 줄을 제거한다."""
    normalized = text.replace("\r\n", "\n").replace("\r", "\n")
    lines = normalized.split("\n")
    while lines and lines[-1] == "":
        lines.pop()
    return lines


def canonicalize_room_text(text: str) -> str:
    """저장용 정규화 텍스트(\\n 줄바꿈 + 끝 개행)를 만든다."""
    lines = normalize_room_lines(text)
    return "\n".join(lines) + "\n"


def validate_room(filename: str, text: str) -> dict[str, Any]:
    """방 템플릿의 필수 규칙(errors)과 BFS 도달성(warnings, unreachable)을 검사한다.
    크기는 첫 줄 길이와 줄 수로 정하고, 크기 규칙을 어기면 칸 검사 없이 돌려준다(width·height 는 None)."""
    errors: list[str] = []
    warnings: list[str] = []
    unreachable: list[list[int]] = []
    result: dict[str, Any] = {
        "name": filename,
        "type": None,
        "width": None,
        "height": None,
        "errors": errors,
        "warnings": warnings,
        "unreachable": unreachable,
    }

    if not is_safe_room_filename(filename):
        errors.append(f"{filename}: 올바른 .txt 파일명이 아니다")
        return result

    room_type = classify_room_type(filename)
    result["type"] = room_type
    if room_type is None:
        errors.append(f"{filename}: 알 수 없는 방 템플릿 이름(start/combat/treasure/boss/shop 접두사, 층 전용은 f2_/f3_ 를 앞에)")

    lines = normalize_room_lines(text)
    height = len(lines)
    width = len(lines[0]) if lines else 0
    if not (ROOM_MIN_HEIGHT <= height <= ROOM_MAX_HEIGHT and height % 2 == 0):
        errors.append(f"{filename}: 높이는 {ROOM_MIN_HEIGHT}~{ROOM_MAX_HEIGHT} 사이의 짝수여야 한다 (현재 {height}줄)")
        return result
    if not (ROOM_MIN_WIDTH <= width <= ROOM_MAX_WIDTH and width % 2 == 0):
        errors.append(f"{filename}: 가로 길이는 {ROOM_MIN_WIDTH}~{ROOM_MAX_WIDTH} 사이의 짝수여야 한다 (현재 {width}칸)")
        return result
    result["width"] = width
    result["height"] = height
    door_entries = door_entry_tiles(width, height)
    door_entry_set = frozenset(door_entries)

    player_spawns = 0
    pedestal_count = 0
    boss_count = 0
    merchant_count = 0
    shelf_count = 0
    important_tiles: list[tuple[int, int, str]] = []

    for ty, line in enumerate(lines):
        if len(line) != width:
            errors.append(f"{filename}:{ty + 1}: 가로 길이는 {width}칸이어야 한다 (현재 {len(line)}칸)")
            continue
        is_row_border = ty == 0 or ty == height - 1
        for tx, ch in enumerate(line):
            is_border = is_row_border or tx == 0 or tx == width - 1
            if is_border and ch != "#":
                errors.append(f"{filename}:{ty + 1}:{tx + 1}: 외곽 테두리는 '#' 벽이어야 한다")
            if ch not in VALID_CHARS:
                errors.append(f"{filename}:{ty + 1}:{tx + 1}: 알 수 없는 타일 문자 '{ch}'")
                continue
            if (tx, ty) in door_entry_set and ch in SOLID_CHARS:
                errors.append(f"{filename}:{ty + 1}:{tx + 1}: 문 앞 통로는 비워야 한다")
            if ch == "@":
                player_spawns += 1
                if player_spawns > 1:
                    errors.append(f"{filename}:{ty + 1}:{tx + 1}: '@' 시작 지점은 방당 하나만 둘 수 있다")
            elif ch == "P":
                pedestal_count += 1
            elif ch == "B":
                boss_count += 1
            elif ch in ("N", "$"):
                if room_type != "shop":
                    errors.append(f"{filename}:{ty + 1}:{tx + 1}: '{ch}' 는 상점 방(shop)에서만 쓸 수 있다")
                elif ch == "N":
                    merchant_count += 1
                else:
                    shelf_count += 1
            if ch in IMPORTANT_CHARS:
                important_tiles.append((tx, ty, ch))

    if room_type == "treasure" and pedestal_count == 0:
        errors.append(f"{filename}: 보물 방에는 'P' 받침대가 최소 1개 필요하다")
    if room_type == "boss" and boss_count == 0:
        errors.append(f"{filename}: 보스 방에는 'B' 스폰 지점이 최소 1개 필요하다")
    if room_type == "shop":
        if merchant_count != 1:
            errors.append(f"{filename}: 상점 방에는 'N' 상인이 정확히 1개 필요하다 (현재 {merchant_count}개)")
        if not (SHOP_SHELF_MIN <= shelf_count <= SHOP_SHELF_MAX):
            errors.append(
                f"{filename}: 상점 방에는 '$' 진열대가 {SHOP_SHELF_MIN}~{SHOP_SHELF_MAX}개 필요하다 (현재 {shelf_count}개)"
            )

    # 가로 길이가 모두 맞을 때만 BFS 도달성 검사를 수행한다.
    if all(len(line) == width for line in lines):
        def passable(x: int, y: int) -> bool:
            if x <= 0 or x >= width - 1 or y <= 0 or y >= height - 1:
                return False
            ch = lines[y][x]
            return ch in VALID_CHARS and ch not in SOLID_CHARS

        seeds = [(tx, ty) for (tx, ty) in door_entries if passable(tx, ty)]
        visited: set[tuple[int, int]] = set()
        if seeds:
            queue = deque([seeds[0]])
            visited.add(seeds[0])
            while queue:
                cx, cy = queue.popleft()
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = cx + dx, cy + dy
                    if (nx, ny) not in visited and passable(nx, ny):
                        visited.add((nx, ny))
                        queue.append((nx, ny))

            for tx, ty in door_entries:
                if passable(tx, ty) and (tx, ty) not in visited:
                    unreachable.append([tx, ty])
                    warnings.append(f"문 앞 통로 ({tx}, {ty})가 다른 문과 연결되지 않는다")

            for tx, ty, ch in important_tiles:
                if (tx, ty) not in visited:
                    unreachable.append([tx, ty])
                    warnings.append(f"'{ch}' 타일 ({tx}, {ty})에 문에서 도달할 수 없다")

    return result


def list_rooms(rooms_dir: Path) -> list[dict[str, Any]]:
    """디렉터리 내 .txt 방 템플릿을 이름 순으로 읽어 검증 결과와 함께 반환한다."""
    rooms: list[dict[str, Any]] = []
    if not rooms_dir.is_dir():
        return rooms
    for path in sorted(rooms_dir.iterdir(), key=lambda p: p.name):
        if not path.is_file() or path.suffix.lower() != ".txt":
            continue
        text = path.read_text(encoding="utf-8")
        result = validate_room(path.name, text)
        result["text"] = canonicalize_room_text(text) if result["width"] is not None else text
        rooms.append(result)
    return rooms


class MapEditorHandler(BaseHTTPRequestHandler):
    """맵 에디터 정적 파일 및 /api/rooms 요청 처리기."""

    def __init__(
        self,
        *args: Any,
        rooms_dir: Path,
        atlas_path: Path,
        html_path: Path,
        **kwargs: Any,
    ) -> None:
        self.rooms_dir = rooms_dir
        self.atlas_path = atlas_path
        self.html_path = html_path
        super().__init__(*args, **kwargs)

    def log_message(self, format: str, *args: Any) -> None:
        # 콘솔 로그를 조용히 유지한다.
        return

    def _send_json(self, status: HTTPStatus, payload: dict[str, Any]) -> None:
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _send_file(self, path: Path, content_type: str) -> None:
        if not path.is_file():
            self.send_error(HTTPStatus.NOT_FOUND, "File not found")
            return
        data = path.read_bytes()
        self.send_response(HTTPStatus.OK)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def _read_json_body(self) -> dict[str, Any] | None:
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return None
        raw = self.rfile.read(length)
        try:
            data = json.loads(raw.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            return None
        return data if isinstance(data, dict) else None

    def do_GET(self) -> None:
        parsed = urlparse(self.path).path
        if parsed == "/":
            self._send_file(self.html_path, "text/html; charset=utf-8")
            return
        if parsed == "/assets/atlas.png":
            self._send_file(self.atlas_path, "image/png")
            return
        if parsed == "/api/rooms":
            self._send_json(HTTPStatus.OK, {"rooms": list_rooms(self.rooms_dir)})
            return
        if parsed == "/api/tiles":
            self._send_json(
                HTTPStatus.OK, {"categories": TILE_CATEGORIES, "tiles": TILE_CATALOG, "size": ROOM_SIZE_RULES}
            )
            return
        self.send_error(HTTPStatus.NOT_FOUND, "Not found")

    def do_POST(self) -> None:
        parsed = urlparse(self.path).path
        if parsed == "/api/validate":
            body = self._read_json_body()
            if body is None or not isinstance(body.get("name"), str) or not isinstance(body.get("text"), str):
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "errors": ["name과 text 문자열이 필요하다"]})
                return
            result = validate_room(body["name"], body["text"])
            result["ok"] = len(result["errors"]) == 0
            self._send_json(HTTPStatus.OK, result)
            return
        self.send_error(HTTPStatus.NOT_FOUND, "Not found")

    def do_PUT(self) -> None:
        parsed = urlparse(self.path).path
        if not parsed.startswith("/api/rooms/"):
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
            return
        name = unquote(parsed[len("/api/rooms/") :])
        if not is_safe_room_filename(name):
            self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "errors": ["잘못된 파일명이다"]})
            return
        body = self._read_json_body()
        if body is None or not isinstance(body.get("text"), str):
            self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "errors": ["text 문자열이 필요하다"]})
            return

        result = validate_room(name, body["text"])
        if result["errors"]:
            result["ok"] = False
            self._send_json(HTTPStatus.BAD_REQUEST, result)
            return

        self.rooms_dir.mkdir(parents=True, exist_ok=True)
        canonical = canonicalize_room_text(body["text"])
        target = self.rooms_dir / name
        fd, tmp_name = tempfile.mkstemp(prefix=".room_", suffix=".tmp", dir=str(self.rooms_dir))
        try:
            with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fp:
                fp.write(canonical)
            os.replace(tmp_name, target)
        finally:
            if os.path.exists(tmp_name):
                os.unlink(tmp_name)

        result["ok"] = True
        result["text"] = canonical
        self._send_json(HTTPStatus.OK, result)

    def do_DELETE(self) -> None:
        parsed = urlparse(self.path).path
        if not parsed.startswith("/api/rooms/"):
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
            return
        name = unquote(parsed[len("/api/rooms/") :])
        if not is_safe_room_filename(name):
            self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "errors": ["잘못된 파일명이다"]})
            return

        target = self.rooms_dir / name
        if not target.is_file():
            self._send_json(HTTPStatus.NOT_FOUND, {"ok": False, "errors": ["파일이 존재하지 않는다"]})
            return

        room_type = classify_room_type(name)
        if room_type is not None:
            same_type = [
                p
                for p in self.rooms_dir.iterdir()
                if p.is_file() and p.suffix.lower() == ".txt" and classify_room_type(p.name) == room_type
            ]
            if len(same_type) <= 1:
                self._send_json(
                    HTTPStatus.BAD_REQUEST,
                    {"ok": False, "errors": [f"'{room_type}' 유형의 마지막 방은 삭제할 수 없다"]},
                )
                return

        target.unlink()
        self._send_json(HTTPStatus.OK, {"ok": True, "name": name})


def create_server(
    host: str = "127.0.0.1",
    port: int = 8765,
    rooms_dir: Path | None = None,
    atlas_path: Path | None = None,
    html_path: Path | None = None,
) -> ThreadingHTTPServer:
    """맵 에디터 HTTP 서버 인스턴스를 생성한다."""
    root = Path(__file__).resolve().parent.parent
    resolved_rooms = rooms_dir if rooms_dir is not None else root / "Game" / "TopView" / "Rooms"
    resolved_atlas = atlas_path if atlas_path is not None else root / "Game" / "TopView" / "Assets" / "atlas.png"
    resolved_html = html_path if html_path is not None else Path(__file__).resolve().parent / "map_editor.html"
    handler = partial(
        MapEditorHandler,
        rooms_dir=resolved_rooms,
        atlas_path=resolved_atlas,
        html_path=resolved_html,
    )
    return ThreadingHTTPServer((host, port), handler)


def main() -> None:
    parser = argparse.ArgumentParser(description="Loom ASCII 방 템플릿 웹 맵 에디터")
    parser.add_argument("--host", default="127.0.0.1", help="바인드 호스트 (기본: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8765, help="바인드 포트 (기본: 8765)")
    parser.add_argument("--rooms-dir", type=Path, default=None, help="방 템플릿 디렉터리 경로")
    parser.add_argument("--no-browser", action="store_true", help="실행 시 브라우저를 자동으로 열지 않는다")
    args = parser.parse_args()

    server = create_server(host=args.host, port=args.port, rooms_dir=args.rooms_dir)
    actual_port = server.server_address[1]
    url = f"http://{args.host}:{actual_port}"
    print(f"Loom Map Editor 실행 중: {url}")
    if not args.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n서버를 종료한다.")
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
