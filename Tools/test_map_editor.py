#!/usr/bin/env python3
"""Tools/map_editor.py 검증 및 HTTP API 테스트."""

from __future__ import annotations

import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request

TOOLS_DIR = Path(__file__).resolve().parent
ROOT_DIR = TOOLS_DIR.parent
sys.path.insert(0, str(TOOLS_DIR))

import map_editor  # noqa: E402

VALID_COMBAT = (
    "####################\n"
    "#..................#\n"
    "#....O........O....#\n"
    "#..................#\n"
    "#......E....E......#\n"
    "#..................#\n"
    "#..................#\n"
    "#....O........O....#\n"
    "#..................#\n"
    "####################\n"
)


def make_room(width: int, height: int, cells: dict[tuple[int, int], str] | None = None) -> str:
    """테두리 '#', 안쪽 '.' 인 방 텍스트를 만들고 cells 의 (x, y) 칸을 덮어쓴다."""
    rows = []
    for y in range(height):
        row = []
        for x in range(width):
            border = x == 0 or y == 0 or x == width - 1 or y == height - 1
            row.append((cells or {}).get((x, y), "#" if border else "."))
        rows.append("".join(row))
    return "\n".join(rows) + "\n"


class MapEditorValidationTests(unittest.TestCase):
    def test_existing_game_rooms_all_valid(self) -> None:
        # 게임이 실제로 읽는 방은 모두 에디터 검증도 통과해야 한다(크기·타일·층 접두사 규칙이 게임과 같은지)
        rooms = map_editor.list_rooms(ROOT_DIR / "Game" / "TopView" / "Rooms")
        self.assertGreaterEqual(len(rooms), 10)
        for room in rooms:
            with self.subTest(room=room["name"]):
                self.assertEqual(room["errors"], [])
                self.assertEqual(room["warnings"], [])

    def test_variable_size_rules(self) -> None:
        min_w, max_w = map_editor.ROOM_MIN_WIDTH, map_editor.ROOM_MAX_WIDTH
        min_h, max_h = map_editor.ROOM_MIN_HEIGHT, map_editor.ROOM_MAX_HEIGHT
        for w, h in ((min_w, min_h), (max_w, max_h), (min_w + 4, min_h + 2)):
            with self.subTest(size=(w, h)):
                res = map_editor.validate_room("combat_99.txt", make_room(w, h))
                self.assertEqual(res["errors"], [])
                self.assertEqual((res["width"], res["height"]), (w, h))
        # 홀수이거나 범위를 벗어나면 크기 오류만 내고 칸 검사는 하지 않는다
        for w, h in ((min_w + 1, min_h), (min_w, min_h + 1), (max_w + 2, min_h), (min_w, max_h + 2), (min_w - 2, min_h)):
            with self.subTest(size=(w, h)):
                res = map_editor.validate_room("combat_99.txt", make_room(w, h))
                self.assertEqual(len(res["errors"]), 1)
                self.assertIsNone(res["width"])

    def test_door_entries_follow_room_size(self) -> None:
        w, h = map_editor.ROOM_MIN_WIDTH + 4, map_editor.ROOM_MIN_HEIGHT + 2
        entries = map_editor.door_entry_tiles(w, h)
        # 문 통로는 각 변의 가운데 두 칸 안쪽이다
        self.assertIn((w // 2 - 1, 1), entries)
        self.assertIn((w - 2, h // 2), entries)
        for x, y in entries:
            with self.subTest(entry=(x, y)):
                res = map_editor.validate_room("combat_99.txt", make_room(w, h, {(x, y): "O"}))
                self.assertTrue(any("문 앞 통로" in e for e in res["errors"]))
        # 기본 크기 방의 문 통로 자리라도 큰 방에서는 막아도 된다
        base = map_editor.door_entry_tiles(map_editor.ROOM_MIN_WIDTH, map_editor.ROOM_MIN_HEIGHT)
        moved = [p for p in base if p not in entries]
        self.assertTrue(moved)
        res = map_editor.validate_room("combat_99.txt", make_room(w, h, {p: "O" for p in moved}))
        self.assertEqual(res["errors"], [])

    def test_floor_prefix_and_hazard_tiles(self) -> None:
        room = make_room(map_editor.ROOM_MIN_WIDTH, map_editor.ROOM_MIN_HEIGHT, {(3, 3): "~", (4, 3): "*"})
        for name, room_type in (("f2_combat_99.txt", "combat"), ("f3_boss_99.txt", "boss"), ("combat_99.txt", "combat")):
            with self.subTest(name=name):
                self.assertEqual(map_editor.classify_room_type(name), room_type)
        self.assertEqual(map_editor.validate_room("f2_combat_99.txt", room)["errors"], [])
        self.assertIsNone(map_editor.classify_room_type("f4_combat_99.txt"))
        self.assertTrue(map_editor.validate_room("f4_combat_99.txt", room)["errors"])

    def test_breakable_tiles(self) -> None:
        w, h = map_editor.ROOM_MIN_WIDTH, map_editor.ROOM_MIN_HEIGHT
        room = make_room(w, h, {(3, 3): "u", (4, 3): "%"})
        self.assertEqual(map_editor.validate_room("combat_99.txt", room)["errors"], [])
        # 부서지는 타일도 막는 타일이라 문 앞 통로에 둘 수 없다
        entry = map_editor.door_entry_tiles(w, h)[0]
        for ch in ("u", "%"):
            with self.subTest(ch=ch):
                self.assertTrue(map_editor.validate_room("combat_99.txt", make_room(w, h, {entry: ch}))["errors"])

    def test_invalid_height_width_border_char_and_entries(self) -> None:
        # 높이 9줄
        bad_height = "\n".join(VALID_COMBAT.splitlines()[:-1])
        self.assertTrue(map_editor.validate_room("combat_99.txt", bad_height)["errors"])

        # 너비 19칸
        lines = VALID_COMBAT.splitlines()
        lines[2] = lines[2][:-1]
        self.assertTrue(map_editor.validate_room("combat_99.txt", "\n".join(lines))["errors"])

        # 외곽 테두리 '#' 누락
        lines = VALID_COMBAT.splitlines()
        lines[0] = "." + lines[0][1:]
        self.assertTrue(map_editor.validate_room("combat_99.txt", "\n".join(lines))["errors"])

        # 알 수 없는 문자 'X'
        lines = VALID_COMBAT.splitlines()
        lines[4] = lines[4][:5] + "X" + lines[4][6:]
        self.assertTrue(map_editor.validate_room("combat_99.txt", "\n".join(lines))["errors"])

        # 문 앞 통로 막힘 ('#' 또는 'O')
        lines = VALID_COMBAT.splitlines()
        lines[1] = lines[1][:9] + "O" + lines[1][10:]
        self.assertTrue(map_editor.validate_room("combat_99.txt", "\n".join(lines))["errors"])

        # '@' 2개
        lines = VALID_COMBAT.splitlines()
        lines[5] = lines[5][:5] + "@" + lines[5][6:12] + "@" + lines[5][13:]
        self.assertTrue(map_editor.validate_room("start_99.txt", "\n".join(lines))["errors"])

        # treasure에 'P' 없음 / boss에 'B' 없음
        self.assertTrue(map_editor.validate_room("treasure_99.txt", VALID_COMBAT)["errors"])
        self.assertTrue(map_editor.validate_room("boss_99.txt", VALID_COMBAT)["errors"])

        # 잘못된 접두사 및 경로 탈출
        self.assertTrue(map_editor.validate_room("unknown_01.txt", VALID_COMBAT)["errors"])
        self.assertTrue(map_editor.validate_room("../combat_01.txt", VALID_COMBAT)["errors"])

    def test_shop_room_rules(self) -> None:
        w, h = map_editor.ROOM_MIN_WIDTH, map_editor.ROOM_MIN_HEIGHT
        valid = {(5, 4): "N", (8, 6): "$", (11, 6): "$"}
        for name in ("shop_99.txt", "f2_shop_99.txt"):
            self.assertEqual(map_editor.classify_room_type(name), "shop")
            self.assertEqual(map_editor.validate_room(name, make_room(w, h, valid))["errors"], [])
        # N 없음
        res = map_editor.validate_room("shop_99.txt", make_room(w, h, {(8, 6): "$"}))
        self.assertTrue(any("'N'" in e for e in res["errors"]))
        # N 2개
        res = map_editor.validate_room("shop_99.txt", make_room(w, h, {**valid, (6, 4): "N"}))
        self.assertTrue(any("'N'" in e for e in res["errors"]))
        # $ 4개 / 0개
        four = {**valid, (13, 6): "$", (14, 6): "$"}
        res = map_editor.validate_room("shop_99.txt", make_room(w, h, four))
        self.assertTrue(any("'$'" in e for e in res["errors"]))
        res = map_editor.validate_room("shop_99.txt", make_room(w, h, {(5, 4): "N"}))
        self.assertTrue(any("'$'" in e for e in res["errors"]))
        # 상점 외 방에서는 N·$ 금지
        for ch in ("N", "$"):
            for name in ("combat_99.txt", "start_99.txt", "f3_boss_99.txt"):
                res = map_editor.validate_room(name, make_room(w, h, {(5, 4): ch}))
                self.assertTrue(any("상점 방" in e for e in res["errors"]), (ch, name))

    def test_unreachable_spawn_warns_only(self) -> None:
        isolated = (
            "####################\n"
            "#..................#\n"
            "#..###.............#\n"
            "#..#E#.............#\n"
            "#..###.............#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n"
        )
        res = map_editor.validate_room("combat_iso.txt", isolated)
        self.assertEqual(res["errors"], [])
        self.assertTrue(res["warnings"])
        self.assertIn([4, 3], res["unreachable"])


class MapEditorHttpTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.rooms_dir = Path(self.tmp.name)
        (self.rooms_dir / "combat_01.txt").write_text(VALID_COMBAT, encoding="utf-8")
        self.server = map_editor.create_server(
            host="127.0.0.1",
            port=0,
            rooms_dir=self.rooms_dir,
            atlas_path=ROOT_DIR / "Game" / "TopView" / "Assets" / "atlas.png",
            html_path=TOOLS_DIR / "map_editor.html",
        )
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.tmp.cleanup()

    def _request(self, method: str, path: str, body: dict | None = None) -> tuple[int, bytes]:
        data = json.dumps(body).encode("utf-8") if body is not None else None
        headers = {"Content-Type": "application/json"} if body is not None else {}
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req) as resp:
                return resp.status, resp.read()
        except urllib.error.HTTPError as err:
            return err.code, err.read()

    def test_static_and_crud_endpoints(self) -> None:
        status, html = self._request("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("Loom ASCII 맵 에디터", html.decode("utf-8"))

        status, png = self._request("GET", "/assets/atlas.png")
        self.assertEqual(status, 200)
        self.assertTrue(png.startswith(b"\x89PNG"))

        status, rooms_raw = self._request("GET", "/api/rooms")
        self.assertEqual(status, 200)
        self.assertEqual(len(json.loads(rooms_raw)["rooms"]), 1)

        status, tiles_raw = self._request("GET", "/api/tiles")
        self.assertEqual(status, 200)
        tiles_data = json.loads(tiles_raw)
        self.assertTrue(tiles_data["categories"])
        self.assertEqual({t["char"] for t in tiles_data["tiles"]}, set(map_editor.VALID_CHARS))
        self.assertEqual({t["char"] for t in tiles_data["tiles"] if t.get("solid")}, set(map_editor.SOLID_CHARS))
        self.assertEqual(tiles_data["size"], map_editor.ROOM_SIZE_RULES)

        # 마지막 combat 파일 삭제는 차단(400)
        status, _ = self._request("DELETE", "/api/rooms/combat_01.txt")
        self.assertEqual(status, 400)

        # 잘못된 방 저장은 차단(400)
        status, _ = self._request("PUT", "/api/rooms/combat_02.txt", {"text": "bad"})
        self.assertEqual(status, 400)

        # 정상 방 저장(200) 후 삭제(200)
        status, _ = self._request("PUT", "/api/rooms/combat_02.txt", {"text": VALID_COMBAT})
        self.assertEqual(status, 200)
        self.assertTrue((self.rooms_dir / "combat_02.txt").is_file())

        status, _ = self._request("DELETE", "/api/rooms/combat_02.txt")
        self.assertEqual(status, 200)
        self.assertFalse((self.rooms_dir / "combat_02.txt").exists())


if __name__ == "__main__":
    unittest.main()
