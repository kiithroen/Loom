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


class MapEditorValidationTests(unittest.TestCase):
    def test_existing_game_rooms_all_valid(self) -> None:
        rooms = map_editor.list_rooms(ROOT_DIR / "Game" / "TopView" / "Rooms")
        self.assertGreaterEqual(len(rooms), 10)
        for room in rooms:
            self.assertEqual(room["errors"], [], msg=f"{room['name']} 오류: {room['errors']}")
            self.assertEqual(room["warnings"], [], msg=f"{room['name']} 경고: {room['warnings']}")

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
