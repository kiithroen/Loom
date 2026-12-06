#!/usr/bin/env python3
"""서바이버 샘플(Game/Survivor/)의 픽셀아트 아틀라스 생성기.

스프라이트는 팔레트 문자 하나가 색 하나인 ASCII 줄로 손으로 그린다('.' 은 투명).
실행하면 Game/Survivor/Assets/atlas.png 와 Game/Survivor/AtlasLayout.h 를 쓴다.
--preview <경로> 를 주면 4배로 키운 미리보기를 그 경로에 따로 저장한다.

생성기는 스스로 검사한다. 줄 길이·줄 수가 선언한 크기와 다르거나, 팔레트 밖 문자·색이 있거나,
사각형이 겹치거나 아틀라스 밖으로 나가면 예외로 멈춘다. 같은 입력이면 같은 바이트를 쓴다.
맞은 적을 그리는 흰 실루엣 사본은 실행 때 framework::AtlasTexture 가 팔레트 kWhite 색으로 붙인다.
빛나는 픽셀(박쥐 눈, 효과의 불씨·마력)은 SPRITE_GLOW 의 스프라이트·팔레트 문자에 발광 배율을 주면
그 픽셀 알파를 발광 텍셀 표시(Framework/SpriteGlow.h, 상수는 그 헤더에서 읽는다)로 쓴다.
"""

import argparse
import re
from pathlib import Path

from PIL import Image

WIDTH = 256
HEIGHT = 256
# 사각형 사이 간격(픽셀). 확대·반전해 그릴 때 옆 그림이 번지지 않게 한다
GUTTER = 1

ROOT = Path(__file__).resolve().parent.parent
ATLAS_PATH = ROOT / "Game" / "Survivor" / "Assets" / "atlas.png"
HEADER_PATH = ROOT / "Game" / "Survivor" / "AtlasLayout.h"
GLOW_HEADER_PATH = ROOT / "Framework" / "SpriteGlow.h"

# 밤 들판·묘지 제한 팔레트. (문자, C++ 이름, RGB) 순서가 AtlasLayout.h 의 순서다
PALETTE_TABLE = [
    ("0", "kInk", (13, 10, 20)),
    ("1", "kNight", (26, 22, 42)),
    ("2", "kGroundDark", (17, 27, 34)),
    ("3", "kGroundMid", (23, 38, 39)),
    ("4", "kGroundLight", (37, 62, 42)),
    ("b", "kBone", (214, 202, 170)),
    ("W", "kWhite", (245, 243, 235)),
    ("s", "kSkin", (226, 170, 128)),
    ("c", "kCloak", (70, 96, 176)),
    ("C", "kCloakDark", (40, 52, 110)),
    ("v", "kViolet", (140, 78, 184)),
    ("z", "kRot", (128, 164, 88)),
    ("Z", "kRotDark", (72, 104, 60)),
    ("r", "kBlood", (178, 34, 52)),
    ("S", "kSteel", (138, 146, 170)),
    ("k", "kSteelDark", (70, 74, 100)),
    ("u", "kSoul", (72, 222, 190)),
    ("m", "kMagic", (140, 214, 255)),
    ("f", "kFire", (238, 118, 40)),
    ("e", "kEmber", (255, 214, 92)),
    ("g", "kGold", (214, 158, 44)),
    ("n", "kGemGreen", (96, 222, 104)),
    ("w", "kWood", (122, 78, 48)),
    ("p", "kPink", (240, 112, 190)),
]
MAX_COLORS = 24
TRANSPARENT = "."
PALETTE = {ch: rgb + (255,) for ch, _, rgb in PALETTE_TABLE}
PALETTE[TRANSPARENT] = (0, 0, 0, 0)


class AtlasError(Exception):
    """아틀라스 검사 실패."""


def read_glow_rule():
    """Framework/SpriteGlow.h 의 (kGlowLevels, kGlowStep). 알파 255 - n 텍셀은 알베도에 1 + n × kGlowStep 을 곱한다."""
    text = GLOW_HEADER_PATH.read_text(encoding="utf-8")
    levels = re.search(r"constexpr int kGlowLevels = (\d+);", text)
    step = re.search(r"constexpr float kGlowStep = ([0-9.]+)f;", text)
    if not levels or not step:
        raise AtlasError(f"{GLOW_HEADER_PATH.relative_to(ROOT)} 에서 kGlowLevels·kGlowStep 을 찾지 못했다")
    return int(levels.group(1)), float(step.group(1))


# 빛나는 픽셀. 스프라이트 이름 → {팔레트 문자: 발광 배율}. 배율은 1 + n × kGlowStep 꼴이어야 한다
FIRE_GLOW = {"W": 4.0, "e": 3.0, "f": 2.0}
MAGIC_GLOW = {"W": 3.0, "m": 2.0}
SOUL_GLOW = {"W": 3.0, "m": 2.0, "u": 1.75}
SPRITE_GLOW = {
    "kBat": {"e": 4.0},
    "kBoltH": MAGIC_GLOW,
    "kBoltD": MAGIC_GLOW,
    "kBoltV": MAGIC_GLOW,
    "kBlade": {"W": 2.0},
    "kShot": {"W": 3.0, "p": 2.0, "v": 1.5},
    "kAuraRune": SOUL_GLOW,
    "kAuraMote": SOUL_GLOW,
    "kFlame": FIRE_GLOW,
    "kFlameSmall": FIRE_GLOW,
    "kBurstCore": FIRE_GLOW,
    "kBurstPuff": FIRE_GLOW,
    "kSlashH": MAGIC_GLOW,
    "kSlashD": MAGIC_GLOW,
    "kSlashV": MAGIC_GLOW,
    "kTelegraph": FIRE_GLOW,
}


def glow_alphas(sprite_names):
    """{스프라이트 이름: {팔레트 문자: 알파}}. 배율이 발광 단계에 맞지 않거나 이름·문자가 없으면 멈춘다."""
    levels, step = read_glow_rule()
    out = {}
    for name, table in SPRITE_GLOW.items():
        if name not in sprite_names:
            raise AtlasError(f"SPRITE_GLOW: 없는 스프라이트 {name}")
        out[name] = {}
        for ch, multiplier in table.items():
            if ch not in PALETTE or ch == TRANSPARENT:
                raise AtlasError(f"SPRITE_GLOW {name}: 팔레트 밖 문자 {ch!r}")
            level = (multiplier - 1.0) / step
            if abs(level - round(level)) > 1e-6 or not 1 <= round(level) <= levels:
                raise AtlasError(f"SPRITE_GLOW {name} {ch!r}: 배율 {multiplier} 는 1 + n × {step} (n = 1 ~ {levels}) 꼴이 아니다")
            out[name][ch] = 255 - round(level)
    return out


# ---------------------------------------------------------------- 그리드 도우미


def blank(w, h):
    return ["." * w for _ in range(h)]


def recolor(lines, mapping):
    """문자 치환한 사본을 돌려준다. mapping 에 없는 문자는 그대로 둔다."""
    return ["".join(mapping.get(ch, ch) for ch in row) for row in lines]


def shift(lines, dx, dy):
    """그림을 (dx, dy) 만큼 옮긴 같은 크기 사본. 밖으로 나간 픽셀은 버린다."""
    h = len(lines)
    w = len(lines[0])
    out = [["."] * w for _ in range(h)]
    for y, row in enumerate(lines):
        for x, ch in enumerate(row):
            nx, ny = x + dx, y + dy
            if ch != "." and 0 <= nx < w and 0 <= ny < h:
                out[ny][nx] = ch
    return ["".join(r) for r in out]


def rot_cw(lines):
    """시계 방향 90도 회전. 정사각형 그림만 쓴다."""
    h = len(lines)
    return ["".join(lines[h - 1 - x][y] for x in range(h)) for y in range(len(lines[0]))]


def rot_ccw(lines):
    return rot_cw(rot_cw(rot_cw(lines)))


def rot180(lines):
    return [row[::-1] for row in lines[::-1]]


def overlay(base, top):
    """top 의 불투명 픽셀을 base 위에 덮은 사본."""
    return ["".join(t if t != "." else b for b, t in zip(rb, rt)) for rb, rt in zip(base, top)]


def thin(lines, keep):
    """keep(x, y) 가 거짓인 불투명 픽셀을 지운다. 반투명 대신 픽셀 수로 옅어짐을 나타낸다."""
    return ["".join(ch if ch == "." or keep(x, y) else "." for x, ch in enumerate(row)) for y, row in enumerate(lines)]


def replace_rows(lines, rows):
    """{줄 번호: 새 줄} 로 줄을 바꾼 사본."""
    out = list(lines)
    for i, row in rows.items():
        out[i] = row
    return out


# ---------------------------------------------------------------- 캐릭터


def player_frames():
    idle = [
        "................",
        "......0000......",
        ".....0wwww0.....",
        ".....0rrrr0.....",
        "...00wwwwwww00..",
        "....0Csss0s0....",
        "....0Cssss0.....",
        "...0ccgcccC0....",
        "..0cccccccCC0...",
        "..0cccccccsC0...",
        "..0ccccccccC0...",
        ".0cCccccCCCC0...",
        "0CC0CCCCCCC0....",
        "....0w0..0w0....",
        "....0ww0.0ww0...",
        ".....00...00....",
    ]
    walk0 = replace_rows(idle, {
        12: "0CC0CCCCCCCC0...",
        13: "...0w0....0w0...",
        14: "...0ww0...0ww0..",
        15: "....00.....00...",
    })
    walk1 = replace_rows(idle, {
        12: ".0C0CCCCCCC0....",
        13: ".....0w0w0......",
        14: ".....0wwww0.....",
        15: "......0000......",
    })
    return [idle], [walk0, walk1]


def bat_frames():
    up = [
        "................",
        "................",
        "0..............0",
        "00............00",
        "0v0..........0v0",
        "0vv0..0..0..0vv0",
        "0vvv0.0vv0.0vvv0",
        ".0vvv0veve0vvv0.",
        ".0vv1vvvvvv1vv0.",
        "..0v0vvvvvv0v0..",
        "..00.0vvvv0.00..",
        ".....0v00v0.....",
        "......0..0......",
        "................",
        "................",
        "................",
    ]
    down = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "......0..0......",
        ".....0v00v0.....",
        "..0000veve0000..",
        ".0vvvvvvvvvvvv0.",
        "0vvvv1vvvv1vvvv0",
        "0vv0v10vv01v0vv0",
        "0v0.0.0vv0.0.0v0",
        "00.....00.....00",
        "................",
        "................",
        "................",
    ]
    return [up, down]


def zombie_frames():
    f0 = [
        "................",
        "................",
        ".....00000......",
        "....0zzzzz0.....",
        "....0zzzrz0.....",
        "....0Zzzzzz0....",
        "....0ZZz000.....",
        "...0wwwZ000000..",
        "...0wwwwzzzzzz0.",
        "...0wwwZ0000000.",
        "...0wwwwwzzzz0..",
        "...0kwkwk00000..",
        "....0kk0k0......",
        "....0kk0kk0.....",
        "....0Z0.0Z0.....",
        "....000.000.....",
    ]
    f1 = replace_rows(f0, {
        12: "....0kkkk0......",
        13: ".....0kk0.......",
        14: ".....0ZZ0.......",
        15: ".....0000.......",
    })
    return [f0, shift(f1, 0, 0)]


def brute_frames():
    f0 = [
        "........................",
        "........................",
        "........................",
        ".........00000..........",
        "........0wwwww0.........",
        ".......0swwwewe0........",
        ".......0wwwwwww0........",
        "....0000wwb0b0w0000.....",
        "...0sswwww00000wwww0....",
        "..0sswwwwwwwwwwwwwww0...",
        "..0swwwwwwwwwwwwwwwwk0..",
        ".0swwwwwwwwwwwwwwwwwwk0.",
        ".0swww0wwwwwwwwwwwwwwk0.",
        ".0sww0.0wwwwwwwwwww0wk0.",
        ".0www0.0kkkkkkkkkk00ww0.",
        ".0ww0..0kkkkkkkkkk00sw0.",
        "..00...0kkrkkkkrkk0.00..",
        ".......0wwww00wwww0.....",
        "......0wwww0..0wwww0....",
        "......0www0....0www0....",
        ".....0wwww0....0wwww0...",
        ".....0kkkk0....0kkkk0...",
        "......0000......0000....",
        "........................",
    ]
    f1 = replace_rows(f0, {
        17: ".......0wwww00wwww0.....",
        18: "........0www00www0......",
        19: "........0www00www0......",
        20: ".......0wwww00wwww0.....",
        21: ".......0kkkk00kkkk0.....",
        22: "........0000..0000......",
    })
    return [f0, shift(f1, 0, 0)]


def knight_frames():
    walk0 = [
        "................",
        ".......0r....0..",
        "......0rr0..0S0.",
        ".....0SSSkk00S0.",
        ".....0SkkkS00S0.",
        ".....0S0ff000S0.",
        ".....0SkkkS00S0.",
        "...0kSSSkkk0gSg0",
        "..0kSkkkkkkkSS0.",
        "..0Skkkgkkkk0w0.",
        "..0kkkkkkkkk00..",
        "...0kkkkkkk0....",
        "...0kkkkkkk0....",
        "....0kk00kk0....",
        "....0kk0.0kk0...",
        "....000..0000...",
    ]
    walk1 = replace_rows(walk0, {
        13: ".....0kkkk0.....",
        14: ".....0kkkkk0....",
        15: ".....0000000....",
    })
    windup = [
        "0...............",
        "0S0.............",
        ".0S0............",
        "..0S0...0r......",
        "...0S0.0rr0.....",
        "....0g00SSkk0...",
        ".....0S0SkkS0...",
        "......00S0ff0...",
        "....0kSSSkkkk0..",
        "...0kSkkkkkkkk0.",
        "...0Skkkgkkkkk0.",
        "...0kkkkkkkkk0..",
        "..0kk0kkkkk0kk0.",
        ".0kk0.00000.0kk0",
        ".0000.......0000",
        "................",
    ]
    return [walk0, walk1], [windup]


def skeleton_frames():
    # 해골 투척병. 뒤팔을 머리 뒤로 치켜들어 던질 뼈를 쥐고 걷는다. 밝은 뼈색이라 밤 바닥 위에서 잘 보인다
    walk0 = [
        "................",
        ".00....0000.....",
        "0WW0..0WWbb0....",
        "0WWW00WWbbbb0...",
        ".00W00Wb11b10...",
        "...0b0bb11b10...",
        "...0b0bbbbbb0...",
        "....0b0b0b0b0...",
        "....0b000000....",
        ".....0bWbbbb0...",
        "......01b110b0..",
        "......0Wbbb0b0..",
        ".......0bb00bb0.",
        "......0b00b0.00.",
        ".....0bb0.0bb0..",
        "......00...00...",
    ]
    # 둘째 프레임은 다리를 모으며 몸 전체가 한 칸 떠오르고 앞팔이 뒤로 흔들린다
    walk1 = replace_rows(shift(walk0, 0, -1), {
        9: "......01b10b0...",
        10: "......0Wbb0b0...",
        11: ".......0bb0b0...",
        12: ".......0b00b0...",
        13: ".......0b0b0....",
        14: "......0bb0bb0...",
        15: ".......00.00....",
    })
    # 던진 자세. 머리·몸·다리는 walk0 과 같은 자리이고, 뼈를 놓은 팔은 앞으로 뻗고 앞팔은 뒤로 젖힌다
    throw = [
        "................",
        ".......0000.....",
        "......0WWbb0....",
        ".....0WWbbbb0...",
        ".....0Wb11b10...",
        ".....0bb11b10...",
        ".....0bbbbbb0...",
        "......0b0b0b0...",
        ".......00000000.",
        ".....00Wbbbbbbb0",
        "....0b01b11000b0",
        "...0b00Wbbb0.00.",
        "...00..0bb0.....",
        "......0b00b0....",
        ".....0bb0.0bb0..",
        "......00...00...",
    ]
    return [walk0, walk1], [throw]


def lich_base():
    return [
        "................................",
        "........................000.....",
        ".......................0uuu0....",
        "..........00000.......0umWWu0...",
        "........00vvvvv00.....0uummu0...",
        ".......0vvvvvvvvv0....0uuuuu0...",
        "......0vvvv111111v0....0uuu0....",
        "......0vvv1bbbbbb10.....000.....",
        "......0vv1bbbbbbbb0.....0w0.....",
        "......0vv1bbuubbuu0.....0w0.....",
        "......0vv1bbbbbbbb0.....0w0.....",
        ".....0vvv11b0b0b0b0.....0w0.....",
        ".....0vvvv11000000......0w0.....",
        "....0vvvvvvvvvvvvv0....0bw0.....",
        "....0vvvvvvvvvvvvvv00000bb0.....",
        "...0vvvvvgvvvvvvv111111bb0......",
        "...0vvvvvgvvvvvvv11000000w0.....",
        "...0vvvvvgvvvvvvvv110...0w0.....",
        "...0vvvvvgvvvvvvvv110...0w0.....",
        "..0vvvvvvgvvvvvvvvv110..0w0.....",
        "..0vvvvvvgvvvvvvvvv110..0w0.....",
        "..0vvvvvvgvvvvvvvvvv110.0w0.....",
        "..0vvvvvvgvvvvvvvvvv110.0w0.....",
        "..0vvvvvvvvvvvvvvvvv1110.0w0....",
        "...01vvvvvvvvvvvvvvv11110w0.....",
        "...0u1vv1vvvv1vvv1v1u10.0w0.....",
        "....0u1u0u1v0u1v0u1u0...0w0.....",
        ".....0u.0.u0.0u0..0u....000.....",
        "......u....u...u...u............",
        "................................",
        "................................",
        "................................",
    ]


def lich_frames():
    base = lich_base()
    float0 = base
    # 둘째 프레임은 한 칸 떠오르고 아래 영혼 꼬리가 흔들린다
    float1 = shift(base, 0, -1)
    float1 = replace_rows(float1, {
        26: ".....0u.0u..0u0.0u......000.....",
        27: "......u....u..u...u.............",
    })
    cast = replace_rows(base, {
        1: ".........................000....",
        2: "......................00uWu00...",
        3: "..........00000......0umWWWmu0..",
        13: "....0vvvvvvvvvvvvv0...0bbw0.....",
        14: "....0vvvvvvvvvvvvvvv00bb0w0.....",
    })
    cast = overlay(cast, [
        "....................u.....u..u..",
        "......................u.........",
        "...................u............",
    ] + ["." * 32] * 29)
    rage_map = {"u": "f", "m": "e", "v": "r", "1": "0", "g": "e"}
    rage0 = recolor(float0, rage_map)
    rage0 = replace_rows(rage0, {9: "......0rr0bbeebbee0.....0w0....."})
    rage1 = recolor(float1, rage_map)
    rage1 = replace_rows(rage1, {8: "......0rr0bbeebbee0.....0w0....."})
    return [float0, float1], [cast], [rage0, rage1]


# ---------------------------------------------------------------- 픽업·오브젝트


def gem_frames(dark, mid, light):
    small = [
        "........",
        "...00...",
        "..0LM0..",
        ".0LMMD0.",
        ".0MMDD0.",
        "..0DD0..",
        "...00...",
        "........",
    ]
    lines = recolor(small, {"L": light, "M": mid, "D": dark})
    glint = replace_rows(lines, {1: "...0W...", 2: "..0WW0.."})
    return [lines, glint]


def gem_mid_frames():
    lines = [
        "........",
        "..0000..",
        ".0WnnZ0.",
        "0nnnnnZ0",
        ".0nnnZ0.",
        "..0nZ0..",
        "...00...",
        "........",
    ]
    glint = replace_rows(lines, {0: "......W.", 1: "..0000WW"})
    return [lines, glint]


def gem_large_frames():
    lines = [
        "..0000..",
        ".0eeeg0.",
        "0eWegggw",
        "0egggggw",
        "0ggggwww",
        ".0ggww0.",
        "..0gw0..",
        "...00...",
    ]
    lines = replace_rows(lines, {2: "0eWeggg0", 3: "0eggggw0", 4: "0ggggww0"})
    glint = replace_rows(lines, {0: "W.0000..", 1: ".0eeeg0W"})
    return [lines, glint]


def chest_frames():
    f0 = [
        "................",
        "................",
        "................",
        "...0000000000...",
        "..0wwwgwwwwww0..",
        ".0wwwwgwwwwwww0.",
        ".0wwwwgwwwwwww0.",
        ".0gggggggggggg0.",
        ".0kkkkk0e0kkkk0.",
        ".0wwwww0g0wwww0.",
        ".0wwwwwg0gwwww0.",
        ".0wwwwwwgwwwww0.",
        ".0gggggggggggg0.",
        ".00000000000000.",
        "................",
        "................",
    ]
    f1 = replace_rows(f0, {
        0: "...W............",
        1: "..WeW...........",
        2: "...W.......W....",
    })
    return [f0, f1]


def place(lines, pattern, x, y):
    """pattern 의 왼쪽 위를 (x, y) 에 두고 불투명 픽셀을 덮은 사본. 밖으로 나간 픽셀은 버린다."""
    out = [list(row) for row in lines]
    for dy, row in enumerate(pattern):
        for dx, ch in enumerate(row):
            if ch != "." and 0 <= y + dy < len(out) and 0 <= x + dx < len(out[0]):
                out[y + dy][x + dx] = ch
    return ["".join(row) for row in out]


def poof_frames():
    # 연기 덩이를 겹쳐 놓는다. 프레임이 지날수록 덩이가 작아지고 바깥으로 퍼지며 위로 뜬다
    big = [
        ".bbb.",
        "bWWbb",
        "bWbbS",
        "bbbSS",
        ".SSS.",
    ]
    mid = [
        ".bb.",
        "bWbS",
        "bbSS",
        ".SS.",
    ]
    small = [
        "b.",
        "bS",
    ]
    f0 = blank(16, 16)
    for x, y in ((6, 9), (2, 7), (9, 7), (4, 4), (8, 3), (5, 7)):
        f0 = place(f0, big, x, y)
    f0 = place(f0, ["u", "u"], 7, 1)
    f1 = blank(16, 16)
    for x, y in ((1, 8), (11, 8), (3, 3), (10, 2), (6, 11)):
        f1 = place(f1, mid, x, y)
    f1 = place(f1, ["u", ".", "u"], 7, 0)
    f2 = blank(16, 16)
    for x, y in ((0, 6), (14, 6), (2, 1), (12, 0), (5, 12), (10, 11)):
        f2 = place(f2, small, x, y)
    f2 = place(f2, ["u"], 8, 0)
    return [f0, f1, f2]


# ---------------------------------------------------------------- 투사체·공격


def bolt_sprites():
    h = [
        "........",
        "........",
        ".....mm.",
        ".ccmmWWm",
        "..cmmWWm",
        ".....mm.",
        "........",
        "........",
    ]
    d = [
        "........",
        ".....mm.",
        "....mWWm",
        "...mWWm.",
        "..cmmm..",
        ".cmm....",
        ".c......",
        "........",
    ]
    return [h], [d], [rot_ccw(h)]


def blade_frames():
    # 두 날 글레이브. 한쪽 날을 그리고 180도 돌린 사본을 겹쳐 대칭을 맞춘다
    arm0 = [
        "................",
        "................",
        "................",
        "................",
        "..............0.",
        ".............0W0",
        "..........000WS0",
        "......0000WWSS0.",
        "......0gg0SSS0..",
        "......0gg00000..",
        "......0000......",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    arm45 = [
        "................",
        "..........000...",
        ".........0WWW0..",
        "..........0WS0..",
        ".........0WSS0..",
        "........0WSS0...",
        "......000SS0....",
        "......0gg0S0....",
        "......0gg0......",
        "......0000......",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    f0 = overlay(arm0, rot180(arm0))
    f1 = overlay(arm45, rot180(arm45))
    return [f0, f1, rot_cw(f0), rot_cw(f1)]


def bottle_frames():
    base = [
        "...ef...",
        "...0f...",
        "..0bb0..",
        "..0nZ0..",
        ".0nnnZ0.",
        ".0WnnZ0.",
        ".0nnZZ0.",
        "..0000..",
    ]
    f1 = rot_cw(base)
    f2 = rot_cw(f1)
    f3 = rot_cw(f2)
    return [base, f1, f2, f3]


def shot_frames():
    f0 = [
        "........",
        "...vv...",
        "..vppv..",
        ".vpWWpv.",
        ".vpWppv.",
        "..vppv..",
        "...vv...",
        "........",
    ]
    f1 = [
        ".p....p.",
        "...vv...",
        "..vppv..",
        ".vpWWpv.",
        ".vpWWpv.",
        "..vppv..",
        "...vv...",
        ".p....p.",
    ]
    return [f0, f1]


def bone_shot_frames():
    # 해골 투척병이 던지는 뼈. 가로(0도)와 비스듬히(45도) 두 장을 그리고 90도 돌려 네 방향을 만든다.
    # 반시계로 돌려 붙여야 축과 밝은 면이 한 방향으로 돈다
    flat = [
        "........",
        ".00..00.",
        "0WW00WW0",
        ".0WWWW0.",
        ".0bbbb0.",
        "0bb00bb0",
        ".00..00.",
        "........",
    ]
    tilted = [
        "....00..",
        "...0WW0.",
        "...0WWb0",
        ".00WWbb0",
        "0WWWb00.",
        "0WWb0...",
        ".0bb0...",
        "..00....",
    ]
    return [flat, tilted, rot_ccw(flat), rot_ccw(tilted)]


def aura_frames():
    rune = [
        "...A....",
        "..A.A...",
        ".A.B.A..",
        "A.BCB.A.",
        ".A.B.A..",
        "..A.A...",
        "...A....",
        "........",
    ]
    rune = shift(rune, 0, 0)
    pulses = [
        {"A": "u", "B": "u", "C": "m"},
        {"A": "u", "B": "m", "C": "W"},
        {"A": "m", "B": "W", "C": "W"},
        {"A": "u", "B": "m", "C": "W"},
    ]
    runes = [recolor(rune, p) for p in pulses]
    motes = [
        [".u..", "umu.", ".u..", "...."],
        ["....", "..m.", ".mWm", "..m."],
    ]
    return runes, motes


def flame_frames():
    f0 = [
        "................",
        "................",
        "........f.......",
        ".......ff.......",
        "......ffe..f....",
        "......fefe.ff...",
        ".....ffeefffe...",
        "....fffeeeffef..",
        "....ffeeWeeeef..",
        "...rffeWWWeeffr.",
        "...rfeeWWWWeefr.",
        "...rffeWWWWeffr.",
        "....rffeeeeffr..",
        ".....rrffffrr...",
        ".......rrrr.....",
        "................",
    ]
    f1 = [
        "................",
        ".........f......",
        ".........ff.....",
        "....f...fef.....",
        "....ff..fef.....",
        ".....ff.feff....",
        ".....fefeeef....",
        "....ffeeeeeff...",
        "....feeeWeeef...",
        "...rfeeWWWeefr..",
        "...rfeWWWWWefr..",
        "...rffeWWWeffr..",
        "....rffeeeffr...",
        ".....rrffffrr...",
        ".......rrrr.....",
        "................",
    ]
    f2 = [
        "................",
        "................",
        ".......f........",
        "......ff....f...",
        "......fef..ff...",
        ".....ffef.fef...",
        ".....feeffeef...",
        "....ffeeeeeeff..",
        "....feeeWWeeef..",
        "...rfeeWWWWeefr.",
        "...rfeeWWWWeefr.",
        "...rffeeWWeeffr.",
        "....rffeeeeffr..",
        ".....rrffffrr...",
        ".......rrrr.....",
        "................",
    ]
    small = [
        [
            "...f....",
            "...ff...",
            "..ffe.f.",
            "..feef..",
            ".rfeWef.",
            ".rfWWefr",
            "..rffrr.",
            "...rr...",
        ],
        [
            "....f...",
            "..f.ff..",
            "..ffef..",
            "..feef..",
            ".rfeWef.",
            ".rfeWWfr",
            "..rffrr.",
            "...rr...",
        ],
        [
            "........",
            "...f....",
            "..ffe...",
            ".ffeef..",
            ".rfWWef.",
            ".rfWWefr",
            "..rffrr.",
            "...rr...",
        ],
    ]
    scorch = [
        "..1..1..",
        ".11111.1",
        "1110011.",
        ".1000011",
        "11000r1.",
        ".110011.",
        "1.1111.1",
        "...1.1..",
    ]
    return [f0, f1, f2], small, [scorch]


def burst_frames():
    c0 = [
        "................",
        "................",
        ".......e........",
        "....e..e..e.....",
        ".....eeWee......",
        "....eWWWWWe.....",
        "...eeWWWWWWe....",
        ".eeeWWWWWWWeee..",
        "...eWWWWWWWe....",
        "....eWWWWWe.....",
        ".....eeWee......",
        "....e..e..e.....",
        ".......e........",
        "................",
        "................",
        "................",
    ]
    c1 = [
        "................",
        ".....ffeff......",
        "...ffeeeeeff....",
        "..feeeWWWeeef...",
        "..feWWWWWWWef...",
        ".feeWWWWWWWeef..",
        ".feWWWWWWWWWef..",
        ".feWWWWWWWWWef..",
        ".feWWWWWWWWWef..",
        ".feeWWWWWWWeef..",
        "..feWWWWWWWef...",
        "..feeeWWWeeef...",
        "...ffeeeeeff....",
        ".....ffeff......",
        "................",
        "................",
    ]
    c2 = [
        ".....kkfkk......",
        "...kff...ffk....",
        "..kf.......fk...",
        ".kf.........fk..",
        ".f...........f..",
        "kf...........fk.",
        "f.............f.",
        "f.............f.",
        "f.............f.",
        "kf...........fk.",
        ".f...........f..",
        ".kf.........fk..",
        "..kf.......fk...",
        "...kff...ffk....",
        ".....kkfkk......",
        "................",
    ]
    c0 = shift(c0, 1, 1)
    c1 = shift(c1, 1, 1)
    c2 = shift(c2, 1, 1)
    p0 = [
        "........",
        "...e....",
        "..eWe...",
        ".eWWWe..",
        "..eWe...",
        "...e....",
        "........",
        "........",
    ]
    p1 = [
        "........",
        "..ff....",
        ".feef...",
        ".feeff..",
        "..fffS..",
        "...SS...",
        "........",
        "........",
    ]
    p2 = [
        "........",
        "..S.....",
        ".S.k....",
        "....S...",
        ".k..S...",
        "..SS....",
        "........",
        "........",
    ]
    return [c0, c1, c2], [p0, p1, p2]


def slash_frames():
    h0 = [
        "........",
        "........",
        "........",
        "mmmWmmmW",
        "WWWWWWWW",
        ".mmmm.mm",
        "........",
        "........",
    ]
    h1 = [
        "........",
        "........",
        "........",
        "m...m...",
        "SmSS.mSm",
        "...m....",
        "........",
        "........",
    ]
    d0 = [
        "......mW",
        ".....mWW",
        "....mWWm",
        "...mWWm.",
        "..mWWm..",
        ".mWWm...",
        "mWWm....",
        "WWm.....",
    ]
    d1 = [
        ".......W",
        "......S.",
        ".....m..",
        "...m.S..",
        "...S....",
        "..S.m...",
        ".m......",
        "S.......",
    ]
    return [h0, h1], [d0, d1], [rot_ccw(h0), rot_ccw(h1)]


def telegraph_frames():
    spark = [
        "........",
        "....A...",
        "...ABA..",
        "..ABCBA.",
        "...ABA..",
        "....A...",
        "........",
        "........",
    ]
    return [recolor(spark, {"A": "r", "B": "f", "C": "e"}), recolor(spark, {"A": "f", "B": "e", "C": "W"})]


# ---------------------------------------------------------------- 바닥


def ground_frames():
    # 가장자리에 걸치는 무늬를 두지 않아 어느 변형끼리 붙여도 이음새가 없다. 대비는 2·3 단계만 쓴다
    t0 = [
        "2222222222222222",
        "2222232222222222",
        "2222222222223222",
        "2232222222222222",
        "2222222223222222",
        "2222222222222222",
        "2222222222222322",
        "2222322222222222",
        "2222222222222222",
        "2222222232222222",
        "2232222222222222",
        "2222222222222232",
        "2222222222222222",
        "2222223222232222",
        "2222222222222222",
        "2222222222222222",
    ]
    t1 = [
        "2222222222222222",
        "2222222222222222",
        "2222223222222222",
        "2222232322222222",
        "2222223222222322",
        "2222222222222222",
        "2322222222222222",
        "2222222222322222",
        "2222222223232222",
        "2222222222342222",
        "2222222222222222",
        "2222222222222222",
        "2222322222222232",
        "2222222222222222",
        "2222222232222222",
        "2222222222222222",
    ]
    t2 = [
        "2222222222222222",
        "2222222223222222",
        "2222222222222222",
        "2222222222222222",
        "2232222222222222",
        "2222222322222222",
        "2222232232222222",
        "2222222222222232",
        "2222222223222222",
        "2222222222222222",
        "2222222222222222",
        "2222222222223222",
        "2222222222222222",
        "2223222222222222",
        "2222222232222222",
        "2222222222222222",
    ]
    t3 = [
        "2222222222222222",
        "2222222222222222",
        "2222322222222222",
        "2223432222222222",
        "2222322222232222",
        "2222222222222222",
        "2222222222222222",
        "2222222222222222",
        "2222222322222222",
        "2222222222222222",
        "2222222222243222",
        "2232222222234222",
        "2222222222222222",
        "2222222222222222",
        "2222223222222322",
        "2222222222222222",
    ]
    return [t0, t1, t2, t3]


def decor_frames():
    grass = [
        "........",
        "........",
        "....Z...",
        ".Z..Z.Z.",
        "..Z.4Z4.",
        ".4Z4Z4Z.",
        "..44344.",
        "........",
    ]
    flower = [
        "........",
        "...p....",
        "..pep...",
        "...p..b.",
        "...4.beb",
        "...4..b.",
        "..434.4.",
        "........",
    ]
    stone = [
        "........",
        "........",
        "........",
        "...000..",
        "..0Sk00.",
        ".0SSkkk0",
        ".0kkkk10",
        "..00000.",
    ]
    # 바닥 뼈는 해골이 던지는 뼈 탄(kBone·kWhite)과 헷갈리지 않게 낡은 회색으로 칠한다
    bone = [
        "........",
        "........",
        "........",
        ".00...00",
        "0SS000S0",
        "0SkkkSS0",
        ".00000k0",
        "......0.",
    ]
    tomb = [
        "..0000..",
        ".0SSSk0.",
        "0SSkSkk0",
        "0SkkkSk0",
        "0SSkSkk0",
        "0Skkkkk0",
        "0kkkkk10",
        "00000000",
    ]
    mushroom = [
        "........",
        "........",
        "..000...",
        ".0rWr0..",
        "0rrrrr0.",
        ".00b00..",
        "..0b0...",
        "..000...",
    ]
    return [grass, flower, stone, bone, tomb, mushroom]


# ---------------------------------------------------------------- 목록·배치


def build_sprites():
    """(이름, w, h, 프레임 목록, 배열 여부) 목록. 순서가 AtlasLayout.h 의 순서다."""
    p_idle, p_walk = player_frames()
    k_walk, k_windup = knight_frames()
    s_walk, s_throw = skeleton_frames()
    l_float, l_cast, l_rage = lich_frames()
    bolt_h, bolt_d, bolt_v = bolt_sprites()
    runes, motes = aura_frames()
    flames, flames_small, scorch = flame_frames()
    burst_core, burst_puff = burst_frames()
    slash_h, slash_d, slash_v = slash_frames()
    return [
        ("kPlayerIdle", 16, 16, p_idle, False),
        ("kPlayerWalk", 16, 16, p_walk, True),
        ("kBat", 16, 16, bat_frames(), True),
        ("kZombie", 16, 16, zombie_frames(), True),
        ("kBrute", 24, 24, brute_frames(), True),
        ("kKnight", 16, 16, k_walk, True),
        ("kKnightWindup", 16, 16, k_windup, False),
        ("kSkeleton", 16, 16, s_walk, True),
        ("kSkeletonThrow", 16, 16, s_throw, False),
        ("kLich", 32, 32, l_float, True),
        ("kLichCast", 32, 32, l_cast, False),
        ("kLichRage", 32, 32, l_rage, True),
        ("kGemSmall", 8, 8, gem_frames("u", "m", "W"), True),
        ("kGemMid", 8, 8, gem_mid_frames(), True),
        ("kGemLarge", 8, 8, gem_large_frames(), True),
        ("kChest", 16, 16, chest_frames(), True),
        ("kDeathPoof", 16, 16, poof_frames(), True),
        ("kBoltH", 8, 8, bolt_h, False),
        ("kBoltD", 8, 8, bolt_d, False),
        ("kBoltV", 8, 8, bolt_v, False),
        ("kBlade", 16, 16, blade_frames(), True),
        ("kBottle", 8, 8, bottle_frames(), True),
        ("kShot", 8, 8, shot_frames(), True),
        ("kBoneShot", 8, 8, bone_shot_frames(), True),
        ("kAuraRune", 8, 8, runes, True),
        ("kAuraMote", 4, 4, motes, True),
        ("kFlame", 16, 16, flames, True),
        ("kFlameSmall", 8, 8, flames_small, True),
        ("kScorch", 8, 8, scorch, False),
        ("kBurstCore", 16, 16, burst_core, True),
        ("kBurstPuff", 8, 8, burst_puff, True),
        ("kSlashH", 8, 8, slash_h, True),
        ("kSlashD", 8, 8, slash_d, True),
        ("kSlashV", 8, 8, slash_v, True),
        ("kTelegraph", 8, 8, telegraph_frames(), True),
        ("kGroundTile", 16, 16, ground_frames(), True),
        ("kGroundDecor", 8, 8, decor_frames(), True),
    ]


def check_sprite(name, w, h, frames, is_array):
    if not frames:
        raise AtlasError(f"{name}: 프레임이 없다")
    if not is_array and len(frames) != 1:
        raise AtlasError(f"{name}: 한 장짜리인데 프레임이 {len(frames)} 장이다")
    for fi, lines in enumerate(frames):
        if len(lines) != h:
            raise AtlasError(f"{name}[{fi}]: 줄 수 {len(lines)} 가 선언한 높이 {h} 와 다르다")
        for li, row in enumerate(lines):
            if len(row) != w:
                raise AtlasError(f"{name}[{fi}] {li}번 줄: 길이 {len(row)} 가 선언한 너비 {w} 와 다르다: {row!r}")
            for ch in row:
                if ch not in PALETTE:
                    raise AtlasError(f"{name}[{fi}] {li}번 줄: 팔레트 밖 문자 {ch!r}")


def pack(items):
    """선반 배치. 높이가 큰 것부터(같으면 선언 순서) 왼쪽에서 오른쪽으로 놓는다.

    items 는 (키, w, h) 목록이고 {키: (x, y)} 를 돌려준다. 정렬 키가 결정적이라 결과도 결정적이다.
    """
    order = sorted(range(len(items)), key=lambda i: (-items[i][2], i))
    placed = {}
    x = 0
    y = 0
    shelf_h = 0
    for i in order:
        key, w, h = items[i]
        if x + w > WIDTH:
            x = 0
            y += shelf_h + GUTTER
            shelf_h = 0
        if y + h > HEIGHT:
            raise AtlasError(f"{key}: 아틀라스({WIDTH}x{HEIGHT})에 자리가 없다")
        placed[key] = (x, y)
        x += w + GUTTER
        shelf_h = max(shelf_h, h)
    return placed


def check_rects(rects):
    """rects: [(이름, x, y, w, h)]. 아틀라스 밖으로 나가거나 서로 겹치면 예외다."""
    for name, x, y, w, h in rects:
        if x < 0 or y < 0 or x + w > WIDTH or y + h > HEIGHT:
            raise AtlasError(f"{name}: 사각형 ({x},{y},{w},{h}) 이 아틀라스 밖으로 나간다")
    for i in range(len(rects)):
        ni, xi, yi, wi, hi = rects[i]
        for j in range(i + 1, len(rects)):
            nj, xj, yj, wj, hj = rects[j]
            if xi < xj + wj and xj < xi + wi and yi < yj + hj and yj < yi + hi:
                raise AtlasError(f"{ni} 와 {nj} 의 사각형이 겹친다")


def stamp(atlas, x, y, lines, glow):
    """glow 는 {팔레트 문자: 발광 텍셀 알파}. 그 문자 픽셀은 알파만 바꿔 쓴다."""
    for dy, row in enumerate(lines):
        for dx, ch in enumerate(row):
            if ch != TRANSPARENT:
                r, g, b, a = PALETTE[ch]
                atlas.putpixel((x + dx, y + dy), (r, g, b, glow.get(ch, a)))


def build():
    """(아틀라스 이미지, [(이름, 배열 여부, [(x, y, w, h)])]) 를 만든다."""
    if len(PALETTE_TABLE) > MAX_COLORS:
        raise AtlasError(f"팔레트가 {len(PALETTE_TABLE)} 색이다. 최대 {MAX_COLORS} 색이다")
    if len({ch for ch, _, _ in PALETTE_TABLE}) != len(PALETTE_TABLE) or TRANSPARENT in {ch for ch, _, _ in PALETTE_TABLE}:
        raise AtlasError("팔레트 문자가 겹친다")
    if len({rgb for _, _, rgb in PALETTE_TABLE}) != len(PALETTE_TABLE):
        raise AtlasError("팔레트 색이 겹친다")

    sprites = build_sprites()
    names = [s[0] for s in sprites]
    if len(set(names)) != len(names):
        raise AtlasError("스프라이트 이름이 겹친다")
    glows = glow_alphas(set(names))

    items = []
    images = {}
    for name, w, h, frames, is_array in sprites:
        check_sprite(name, w, h, frames, is_array)
        for fi, lines in enumerate(frames):
            items.append(((name, fi), w, h))
            images[(name, fi)] = lines

    placed = pack(items)
    check_rects([(f"{k[0]}[{k[1]}]", placed[k][0], placed[k][1], w, h) for k, w, h in items])

    atlas = Image.new("RGBA", (WIDTH, HEIGHT), PALETTE[TRANSPARENT])
    for key, _, _ in items:
        x, y = placed[key]
        stamp(atlas, x, y, images[key], glows.get(key[0], {}))

    allowed = set(PALETTE.values())
    allowed |= {PALETTE[ch][:3] + (a,) for table in glows.values() for ch, a in table.items()}
    bad = {px for px in atlas.getdata() if px not in allowed}
    if bad:
        raise AtlasError(f"팔레트 밖 색이 있다: {sorted(bad)}")

    layout = []
    for name, w, h, frames, is_array in sprites:
        rects = []
        for fi in range(len(frames)):
            x, y = placed[(name, fi)]
            rects.append((x, y, w, h))
        layout.append((name, is_array, rects))
    return atlas, layout


def render_header(layout):
    out = [
        "// 생성 파일이다. Tools/generate_survivor_atlas.py 를 고치고 다시 돌린다. 손으로 고치지 않는다",
        "#pragma once",
        "",
        "namespace survivor::atlas {",
        "",
        "// 아틀라스 안의 사각형(픽셀)",
        "struct Sprite {",
        "    int x;",
        "    int y;",
        "    int w;",
        "    int h;",
        "};",
        "",
        "struct Rgba {",
        "    unsigned char r;",
        "    unsigned char g;",
        "    unsigned char b;",
        "    unsigned char a;",
        "};",
        "",
        f"inline constexpr int kWidth = {WIDTH};",
        f"inline constexpr int kHeight = {HEIGHT};",
        "",
    ]

    def lit(r):
        return "{" + ", ".join(str(v) for v in r) + "}"

    for name, is_array, rects in layout:
        if is_array:
            out.append(f"inline constexpr Sprite {name}[{len(rects)}] = {{{', '.join(lit(r) for r in rects)}}};")
        else:
            out.append(f"inline constexpr Sprite {name} = {lit(rects[0])};")
    out.append("")
    out.append("namespace palette {")
    for _, cname, (r, g, b) in PALETTE_TABLE:
        out.append(f"inline constexpr Rgba {cname} = {{{r}, {g}, {b}, 255}};")
    out.append("}  // namespace palette")
    out.append("")
    out.append("}  // namespace survivor::atlas")
    out.append("")
    return "\n".join(out)


def save_preview(atlas, path):
    scale = 4
    # 발광 텍셀 알파는 불투명으로 보고 섞는다
    levels, _ = read_glow_rule()
    opaque = atlas.copy()
    opaque.putalpha(atlas.getchannel("A").point(lambda a: 255 if 255 - levels <= a < 255 else a))
    bg = Image.new("RGBA", atlas.size, (52, 50, 62, 255))
    bg.alpha_composite(opaque)
    big = bg.resize((atlas.width * scale, atlas.height * scale), Image.NEAREST)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    big.convert("RGB").save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--preview", metavar="PATH", help="4배로 키운 미리보기 PNG 를 이 경로에 저장한다")
    args = parser.parse_args()

    atlas, layout = build()
    ATLAS_PATH.parent.mkdir(parents=True, exist_ok=True)
    atlas.save(ATLAS_PATH, optimize=False)
    HEADER_PATH.write_bytes(render_header(layout).encode("utf-8"))
    used = len({px[:3] for px in atlas.getdata() if px[3] != 0})
    print(f"wrote {ATLAS_PATH.relative_to(ROOT)} ({WIDTH}x{HEIGHT}, {used}/{len(PALETTE_TABLE)} colors)")
    print(f"wrote {HEADER_PATH.relative_to(ROOT)} ({len(layout)} sprites)")
    if args.preview:
        save_preview(atlas, args.preview)
        print(f"wrote preview {args.preview}")


if __name__ == "__main__":
    main()
