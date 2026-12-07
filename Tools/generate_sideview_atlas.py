#!/usr/bin/env python3
"""횡스크롤 샘플 스프라이트 아틀라스 생성기.

캐릭터·효과·문·횃불을 묶은 Game/SideView/Assets/atlas.png, 칸에 까는 타일(고체·뒷벽·그림자·발판)을 16px 격자로 둔
Game/SideView/Assets/tileset.png, 둘의 사각형 표 Game/SideView/AtlasLayout.h 를 만든다. 타일셋은 LDtk 타일셋으로도 쓴다:
가장자리 여백(padding)과 타일 사이 간격(spacing)을 두고, 타일 번호는 열 + 행 × 열 수(LDtk 의 tileId)다.
맞은 순간 번쩍임에 쓰는 흰 실루엣 사본은 실행 때 framework::AtlasTexture 가 붙인다.
캐릭터는 윤곽선 없이 그린 뒤 auto_outline 이 바깥 윤곽을 두른다. 모두 오른쪽을 보고 그리며 왼쪽은 그릴 때 뒤집는다.
빛나는 픽셀(탄·폭발·충전 불꽃)은 SPRITE_GLOW 의 스프라이트·팔레트 문자에 발광 배율을 주면 발광 텍셀(알파 255 - n,
Framework/SpriteGlow.h)로 쓴다.

사용: python Tools/generate_sideview_atlas.py [--preview 미리보기.png]
"""

import argparse
import math
import re
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ATLAS_PATH = ROOT / "Game" / "SideView" / "Assets" / "atlas.png"
TILESET_PATH = ROOT / "Game" / "SideView" / "Assets" / "tileset.png"
LAYOUT_PATH = ROOT / "Game" / "SideView" / "AtlasLayout.h"
GLOW_HEADER_PATH = ROOT / "Framework" / "SpriteGlow.h"
ATLAS_WIDTH = 256
# 스프라이트 둘레와 아틀라스 가장자리에 비워 두는 텍셀 수. 림 라이트(SpriteMaterial::rim)가 텍셀마다 두 칸 안의 이웃을
# 읽으므로 옆 스프라이트가 이웃으로 읽히지 않게 한다
SPRITE_GAP = 2
# 타일셋 격자. 칸 둘레 띠(with_apron, SPRITE_GAP 폭)가 여백과 간격 안에 들어가므로 간격은 띠 두 겹(이웃한 두 칸 몫), 여백은 한 겹이다.
# 림 라이트는 두 칸 안의 이웃만 읽으므로 옆 칸의 띠는 읽히지 않는다
TILE_SIZE = 16
TILESET_COLUMNS = 16
TILESET_PADDING = SPRITE_GAP
TILESET_SPACING = 2 * SPRITE_GAP

# 글자 -> (C++ 이름, RGBA). '.' 은 투명이다
PALETTE = {
    ".": ("Clear", (0, 0, 0, 0)),
    "0": ("Outline", (13, 11, 20, 255)),
    "1": ("Night", (28, 26, 46, 255)),
    "2": ("Shade", (43, 42, 69, 255)),
    "3": ("StoneDark", (61, 61, 92, 255)),
    "4": ("Stone", (90, 90, 125, 255)),
    "5": ("StoneLight", (133, 133, 166, 255)),
    "6": ("Silver", (194, 194, 214, 255)),
    "W": ("White", (244, 244, 248, 255)),
    "g": ("MossDark", (47, 94, 58, 255)),
    "G": ("Moss", (95, 160, 78, 255)),
    "l": ("MossLight", (168, 214, 114, 255)),
    "n": ("WoodDark", (107, 68, 38, 255)),
    "N": ("Wood", (168, 112, 60, 255)),
    "y": ("Brass", (242, 193, 78, 255)),
    "o": ("Orange", (224, 120, 47, 255)),
    "r": ("RedDark", (140, 42, 60, 255)),
    "R": ("Red", (224, 74, 90, 255)),
    "c": ("Teal", (63, 184, 201, 255)),
    "C": ("TealLight", (138, 230, 224, 255)),
    "b": ("Navy", (36, 82, 122, 255)),
    "s": ("Skin", (240, 200, 160, 255)),
    "p": ("PurpleDark", (110, 52, 140, 255)),
    "P": ("Purple", (192, 102, 224, 255)),
    "k": ("Pink", (255, 110, 160, 255)),
}


# 빛나는 픽셀. 스프라이트 묶음 이름(all_sprites 의 키, 프레임 모두에 적용) → {팔레트 문자: 발광 배율}.
# 배율은 1 + n × kGlowStep 꼴이어야 한다
SPRITE_GLOW = {
    "Shot": {"W": 3.0, "y": 2.0, "o": 1.5},
    "ChargedShot": {"W": 3.0, "C": 2.0, "c": 1.5},
    "EnemyShot": {"W": 3.0, "k": 2.0, "r": 1.5},
    "Explosion": {"W": 4.0, "y": 3.0, "o": 2.0, "R": 1.5},
    "Spark": {"W": 3.0, "y": 2.0, "C": 2.0},
    "Torch": {"W": 3.0, "y": 2.0, "o": 1.5},
}


def read_glow_rule():
    """Framework/SpriteGlow.h 의 (kGlowLevels, kGlowStep). 알파 255 - n 텍셀은 알베도에 1 + n × kGlowStep 을 곱한다."""
    text = GLOW_HEADER_PATH.read_text(encoding="utf-8")
    levels = re.search(r"constexpr int kGlowLevels = (\d+);", text)
    step = re.search(r"constexpr float kGlowStep = ([0-9.]+)f;", text)
    if not levels or not step:
        raise SystemExit(f"{GLOW_HEADER_PATH.relative_to(ROOT)} 에서 kGlowLevels·kGlowStep 을 찾지 못했다")
    return int(levels.group(1)), float(step.group(1))


def glow_alphas(group_names):
    """{묶음 이름: {팔레트 문자: 알파}}. 배율이 발광 단계에 맞지 않거나 이름·문자가 없으면 멈춘다."""
    levels, step = read_glow_rule()
    out = {}
    for name, table in SPRITE_GLOW.items():
        if name not in group_names:
            raise SystemExit(f"SPRITE_GLOW: 없는 스프라이트 {name}")
        out[name] = {}
        for ch, multiplier in table.items():
            if ch not in PALETTE or ch == ".":
                raise SystemExit(f"SPRITE_GLOW {name}: 팔레트 밖 문자 {ch!r}")
            level = (multiplier - 1.0) / step
            if abs(level - round(level)) > 1e-6 or not 1 <= round(level) <= levels:
                raise SystemExit(f"SPRITE_GLOW {name} {ch!r}: 배율 {multiplier} 는 1 + n × {step} (n = 1 ~ {levels}) 꼴이 아니다")
            out[name][ch] = 255 - round(level)
    return out


class Grid:
    def __init__(self, w, h, fill="."):
        self.w = w
        self.h = h
        self.px = [[fill] * w for _ in range(h)]
        # 둘레 띠(with_apron)의 폭. 레이아웃 사각형은 띠를 뺀 안쪽이다
        self.inset = 0

    def get(self, x, y):
        if 0 <= x < self.w and 0 <= y < self.h:
            return self.px[y][x]
        return "."

    def put(self, x, y, ch):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = ch

    def rect(self, x, y, w, h, ch):
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                self.put(xx, yy, ch)

    # lines 의 '.' 은 건너뛰고 나머지 글자만 (ox, oy) 부터 덮어쓴다
    def layer(self, lines, ox=0, oy=0):
        for dy, line in enumerate(lines):
            for dx, ch in enumerate(line):
                if ch != ".":
                    self.put(ox + dx, oy + dy, ch)
        return self

    def copy(self):
        g = Grid(self.w, self.h)
        g.px = [row[:] for row in self.px]
        g.inset = self.inset
        return g


def with_apron(g, top, right, bottom, left):
    """g 둘레에 SPRITE_GAP 폭의 띠를 두른 사본. 림 라이트는 스프라이트 밖 이웃 텍셀로 가장자리를 찾으므로, 다른 칸으로
    이어지는 쪽(True)은 가장자리 픽셀을 늘려 채워 경계로 보이지 않게 하고 트인 쪽은 비운다. 모서리는 맞닿은 두 쪽이 다
    이어질 때만 채운다(칸 이웃 네 방향만 알므로 대각선만 빈 안쪽 모서리는 채운 것으로 본다)."""
    a = SPRITE_GAP
    out = Grid(g.w + 2 * a, g.h + 2 * a)
    out.inset = a
    for y in range(-a, g.h + a):
        for x in range(-a, g.w + a):
            joined_x = 0 <= x < g.w or (x < 0 and left) or (x >= g.w and right)
            joined_y = 0 <= y < g.h or (y < 0 and top) or (y >= g.h and bottom)
            if joined_x and joined_y:
                out.put(x + a, y + a, g.px[min(max(y, 0), g.h - 1)][min(max(x, 0), g.w - 1)])
    return out


def grid_from(lines):
    g = Grid(max(len(l) for l in lines), len(lines))
    return g.layer(lines)


# 불투명 픽셀에 4방향으로 닿은 투명 픽셀을 윤곽 색으로 칠한다
def auto_outline(g, ch="0"):
    out = g.copy()
    for y in range(g.h):
        for x in range(g.w):
            if g.get(x, y) != ".":
                continue
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                if g.get(x + dx, y + dy) not in (".", ch):
                    out.put(x, y, ch)
                    break
    return out


def hash2(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) & 0xFFFF


# ---------------------------------------------------------------------------------------------------------------
# 플레이어: 고글을 쓴 후드 차림의 탐색자. 16x24 칸, 발은 맨 아랫줄이다. 몸통 판정(12x22)의 아래 가운데에 맞춰 그린다

HEAD = [
    "................",
    ".....bbbbb......",
    "...bbccccccc....",
    "..bcccccccccc...",
    "..bccccccccccc..",
    "..bcyyyyyyyyy...",
    "..bcyCWCyCWCy...",
    "..bccssssssss...",
    "..bbcsssssrss...",
    "...bbsssss......",
]

SCARF = [
    "..RRRRRRRR......",
    ".RRr............",
    ".Rr.............",
]

TORSO = [
    "...bcccccc......",
    "...bccccc5566...",
    "...bcccccs5555y.",
    "...byyyyyy......",
    "...bccccccc.....",
    "...bcc...cc.....",
]

LEGS_STAND = [
    "....33...33.....",
    "....33...33.....",
    "....33...33.....",
    "....nn...nn.....",
    "...nnn..nnnn....",
    "...000..0000....",
]

LEGS_RUN = [
    [
        "....333.33......",
        "...33....33.....",
        "..33......33....",
        "..nn.......nn...",
        ".nnn.......nnnn.",
        ".000.......0000.",
    ],
    [
        ".....3333.......",
        ".....33.33......",
        "....33...33.....",
        "....nn...nnnn...",
        "...nnn...000....",
        "...000..........",
    ],
    [
        ".....33333......",
        "....33...33.....",
        "...33.....33....",
        "...nn......nn...",
        "..nnn......nnnn.",
        "..000......0000.",
    ],
    [
        ".....3333.......",
        "......33.33.....",
        "......33..nn....",
        ".....nnnn.nnn...",
        ".....000..000...",
        "................",
    ],
]

LEGS_JUMP = [
    "....333.333.....",
    "...33....33.....",
    "...nn....nnnn...",
    "..nnn....000....",
    "..000...........",
    "................",
]

LEGS_FALL = [
    "....33...33.....",
    "....33...33.....",
    "...33.....33....",
    "...nn.....nn....",
    "..nnn.....nnn...",
    "..000.....000...",
]


def player_frame(legs, head_dy=0, torso_dy=0, scarf=SCARF):
    g = Grid(16, 24)
    g.layer(legs, 0, 18)
    g.layer(TORSO, 0, 12 + torso_dy)
    g.layer(HEAD, 0, head_dy)
    g.layer(scarf, 0, 10 + head_dy)
    return auto_outline(g)


def player_sprites():
    sprites = {}
    sprites["PlayerIdle"] = [player_frame(LEGS_STAND), player_frame(LEGS_STAND, head_dy=1, torso_dy=0)]
    run_scarf = [
        ["..RRRRRRRR......", "RRr.............", "r..............."],
        ["..RRRRRRRR......", ".RRr............", "..r............."],
    ]
    sprites["PlayerRun"] = [
        player_frame(LEGS_RUN[0], scarf=run_scarf[0]),
        player_frame(LEGS_RUN[1], head_dy=-1, torso_dy=-1, scarf=run_scarf[1]),
        player_frame(LEGS_RUN[2], scarf=run_scarf[0]),
        player_frame(LEGS_RUN[3], head_dy=-1, torso_dy=-1, scarf=run_scarf[1]),
    ]
    up_scarf = ["..RRRRRRRR......", "..Rr............", "..r............."]
    sprites["PlayerJump"] = player_frame(LEGS_JUMP, scarf=["..RRRRRRRR......", ".Rr.............", "Rr.............."])
    sprites["PlayerFall"] = player_frame(LEGS_FALL, scarf=up_scarf)

    # 벽 미끄럼: 등 뒤(왼쪽) 벽에 손을 짚고 무릎을 굽힌다
    wall = Grid(16, 24)
    wall.layer([
        "....33...33.....",
        "....33..33......",
        "...33...nn......",
        "...nn..nnn......",
        "..nnn..000......",
        "..000...........",
    ], 0, 18)
    wall.layer(TORSO, 0, 12)
    wall.layer(["s..", "s.."], 1, 13)
    wall.layer(HEAD, 0, 0)
    wall.layer(["..RRRRRRRR......", "..Rr............", "...r............"], 0, 10)
    sprites["PlayerWall"] = auto_outline(wall)

    # 대시: 앞으로 숙이고 다리를 뒤로 뻗는다. 목도리가 수평으로 날린다
    dash = Grid(16, 24)
    dash.layer([
        "....3333........",
        "...33..33.......",
        "..33....nnnn....",
        ".nn.....000.....",
        "nnn.............",
        "000.............",
    ], 0, 18)
    dash.layer(TORSO, 1, 12)
    dash.layer(HEAD, 1, 1)
    dash.layer(["...RRRRRRRR.....", "RRRRr...........", "................"], 0, 11)
    sprites["PlayerDash"] = auto_outline(dash)

    # 슬라이드: 20x14, 발을 앞으로 뻗고 미끄러진다. 몸통 판정(12x12)의 아래 가운데에 맞춘다
    slide = Grid(20, 14)
    slide.layer([
        "........bbbbb.......",
        "......bbccccccc.....",
        ".....bcccccccccc....",
        ".....bcyCWyyCWCy....",
        ".....bccyyyyyyyy....",
        "RRr..bbcsssssrs.....",
        ".RRRRRRRRRccc5566...",
        "....bccccccs55556y..",
        "...bbyyyyyyy........",
        "..bcccc333333333....",
        ".bccc..3333333nnnn..",
        ".nnn..........nnnnn.",
        ".000..........00000.",
        "....................",
    ], 0, 0)
    sprites["PlayerSlide"] = auto_outline(slide)

    # 피격: 고개를 젖히고 팔을 벌린다
    hurt = Grid(16, 24)
    hurt.layer([
        "....33...33.....",
        "...33.....33....",
        "...33.....33....",
        "...nn.....nn....",
        "..nnn.....nnn...",
        "..000.....000...",
    ], 0, 18)
    hurt.layer([
        "s..bcccccc..s...",
        ".s.bccccccc.s...",
        "..sbcccccccs....",
        "...byyyyyy......",
        "...bccccccc.....",
        "...bcc...cc.....",
    ], 0, 12)
    hurt.layer([
        "................",
        "....bbbbb.......",
        "..bbccccccc.....",
        ".bcccccccccc....",
        ".bccccccccccc...",
        ".bccyyyyyyyy....",
        ".bcyWWyyWWWy....",
        ".bccyyyyyyyy....",
        ".bbcsssssss.....",
        "..bbsssrrs......",
    ], 0, 1)
    hurt.layer(["..RRRRRRRR......", "RRr.............", "................"], 0, 11)
    sprites["PlayerHurt"] = auto_outline(hurt)
    return sprites


# ---------------------------------------------------------------------------------------------------------------
# 잡몹

def walker_sprites():
    # 주황 껍질 딱정벌레. 16x16, 몸통 판정(14x14)의 아래 가운데에 맞춘다
    body = [
        "................",
        "................",
        "................",
        ".....nnnnn......",
        "...nnoooooonn...",
        "..noooyyoooooo..",
        "..nooyyooooooo..",
        ".noooooooooo00W.",
        ".noooooooooo0WW.",
        ".nnooooooooooo0.",
        "..nnnnnnnnnnnn..",
        "...3333333333...",
    ]
    legs = [
        [
            "...0..0..0..0...",
            "..0..0..0..0....",
            "..0..0..0..0....",
            "................",
        ],
        [
            "....0..0..0..0..",
            "....0..0..0..0..",
            "...0..0..0..0...",
            "................",
        ],
    ]
    frames = []
    for leg in legs:
        g = Grid(16, 16)
        g.layer(leg, 0, 12)
        g.layer(body, 0, 0)
        frames.append(auto_outline(g))
    return {"Walker": frames}


def turret_sprites():
    # 껍데기를 닫고 버티다 열어 쏘는 조개 포탑. 16x16
    closed = Grid(16, 16).layer([
        "................",
        "................",
        "................",
        "................",
        "......5555......",
        "....55666655....",
        "...5566666655...",
        "..554444444455..",
        "..44444444444R..",
        "..00000000000R..",
        "..33333333333R..",
        "..333333333333..",
        "...3333333333...",
        "..5555555555555.",
        ".54444444444444.",
        ".33333333333333.",
    ])
    opened = Grid(16, 16).layer([
        "................",
        "......5555......",
        "....55666655....",
        "...5566666655...",
        "..554444444455..",
        "..4444444444....",
        "..0000000000....",
        "...rrrkkkk......",
        "..rrkkWWWkk.....",
        "..rkkW00Wkk.....",
        "..rrkkWWWkk.....",
        "..33333333333...",
        "...3333333333...",
        "..5555555555555.",
        ".54444444444444.",
        ".33333333333333.",
    ])
    return {"TurretClosed": auto_outline(closed), "TurretOpen": auto_outline(opened)}


def boss_sprites():
    # 뿔 달린 자주 갑각 골렘. 32x32, 몸통 판정(24x28)의 아래 가운데에 맞춘다
    top = [
        "...........................6....",
        "..........................66....",
        "........................W66.....",
        "...........pppppp......666......",
        "........ppPPPPPPPpp...66........",
        "......ppPPPPPPPPPPPPpp6p........",
        ".....pPPPPPPPPPPPPPPPPPPpp......",
        "....pPPPPPpPPPPPPPpPPPPPPPp.....",
        "...pPPPPPPpPPPPPPPpPPPPPPPPp....",
        "...pPPPPPPpPPPPPPPpPPPPPPPPPp...",
        "..pPPPPPPpPPPPPPPpPPPPPPRRRRp...",
        "..pPPPPPPpPPPPPPPpPPPPPRyyWRp...",
        "..pPPPPPPpPPPPPPPpPPPPPPRRRRpp..",
        "..ppPPPPPpPPPPPPPpPPPPPPPPPPpp..",
        "...pppPPPpPPPPPPPpPPPPPPPPPp6...",
        "....pppppppppppppppppppppp66W...",
        ".....333333333333333333333......",
        ".....344444444444444444443......",
        ".....344444444444444444443......",
        "......3333333333333333333.......",
    ]
    legs_a = [
        "......000......000......000.....",
        ".....0330.....0330.....0330.....",
        ".....0330......0330.....0330....",
        "....03330......03330....03330...",
        "....0000.......0000.....0000....",
        "................................",
    ]
    legs_b = [
        ".......000......000......000....",
        ".......0330.....0330....0330....",
        "......0330.....0330.....0330....",
        ".....03330....03330....03330....",
        ".....0000.....0000.....0000.....",
        "................................",
    ]
    legs_air = [
        "......0000.....0000.....0000....",
        ".......00.......00.......00.....",
        "................................",
        "................................",
        "................................",
        "................................",
    ]

    def frame(legs, dy=0):
        g = Grid(32, 32)
        g.layer(legs, 0, 27)
        g.layer(top, 0, 7 + dy)
        return auto_outline(g)

    guard = Grid(32, 32)
    guard.layer(legs_a, 0, 27)
    guard.layer(top, 0, 8)
    # 막는 동안은 갑각을 내려 덮고 틈새가 붉게 빛난다
    guard.layer([
        "..pppppppppppppppppppppppppp....",
        "..pPPPPPPRPPPPPPPRPPPPPPPPPPp...",
        "..pPPPPPPRPPPPPPPRPPPPPPPPPPp...",
        "..pppppppRRRpppppRRRpppppppp....",
    ], 0, 20)
    sprites = {
        "BossWalk": [frame(legs_a), frame(legs_b, 1)],
        "BossAir": frame(legs_air, -1),
        "BossGuard": auto_outline(guard),
    }
    # 체력이 절반 이하면 갑각 위에 덧그리는 금
    cracks = Grid(32, 32).layer([
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        ".............0..................",
        "............0.0.................",
        "..........00...0........0.......",
        ".........0......0......0........",
        "................0....00.........",
        "...............0...0............",
        "..............0..00.............",
        "......0..................0......",
        ".......0................0.......",
        "........00...........000........",
    ])
    sprites["BossCracks"] = cracks
    return sprites


# ---------------------------------------------------------------------------------------------------------------
# 투사체·효과

def projectile_sprites():
    shot = [
        grid_from(["..ooyy..", ".oyyyWW.", "..ooyy.."]),
        grid_from(["...oyy..", "ooyyyWW.", "...oyy.."]),
    ]
    charged = []
    for phase in range(2):
        g = Grid(16, 12)
        for y in range(12):
            for x in range(16):
                dx = (x - 10.5) / 1.0
                dy = (y - 5.5) / 1.0
                d = math.hypot(dx, dy)
                if d < 2.2:
                    g.put(x, y, "W")
                elif d < 3.6:
                    g.put(x, y, "C")
                elif d < 5.2:
                    g.put(x, y, "c")
        # 꼬리
        tail = (["bbcc", ".bbc", "bbcc"], ["bccc", "bbc.", "bccc"])[phase]
        g.layer(tail, 1, 4)
        g.layer(["b", ".", "b"], 0, 4 + phase)
        charged.append(g)
    enemy = []
    for phase in range(2):
        g = Grid(8, 8)
        for y in range(8):
            for x in range(8):
                d = math.hypot(x - 3.5, y - 3.5)
                if d < 1.6 - phase * 0.4 + 0.4:
                    g.put(x, y, "W")
                elif d < 2.8:
                    g.put(x, y, "k")
                elif d < 3.9:
                    g.put(x, y, "r")
        enemy.append(g)
    explosion = []
    for i in range(5):
        g = Grid(24, 24)
        t = i / 4.0
        outer = 4.0 + t * 7.5
        inner = max(0.0, outer - 3.0 - t * 1.5)
        for y in range(24):
            for x in range(24):
                d = math.hypot(x - 11.5, y - 11.5)
                if d > outer or d < inner:
                    continue
                k = (d - inner) / max(0.1, outer - inner)
                if i >= 3 and hash2(x, y, i) % 3 == 0:
                    continue
                if i == 4:
                    g.put(x, y, "4" if k > 0.5 else "3")
                elif k > 0.75:
                    g.put(x, y, "R" if i >= 2 else "o")
                elif k > 0.4:
                    g.put(x, y, "o" if i >= 2 else "y")
                else:
                    g.put(x, y, "y" if i >= 1 else "W")
        explosion.append(g)
    spark = [grid_from([".y.", "yWy", ".y."]), grid_from([".C.", "CWC", ".C."])]
    return {
        "Shot": shot,
        "ChargedShot": charged,
        "EnemyShot": enemy,
        "Explosion": explosion,
        "Spark": spark,
    }


# ---------------------------------------------------------------------------------------------------------------
# 타일. 고체는 위·오른쪽·아래·왼쪽이 비었는지(1·2·4·8 비트)로 고른 16 칸 x 무늬 2 가지다

def stone_base(variant):
    g = Grid(16, 16, "4")
    for y in range(16):
        row = y // 4
        offset = 4 if row % 2 else 0
        for x in range(16):
            bx = (x + offset) % 8
            by = y % 4
            if by == 3 or bx == 7:
                g.put(x, y, "3")
            elif by == 0 or bx == 0:
                g.put(x, y, "5")
            else:
                h = hash2(x, y, variant + 11)
                if h % 11 == 0:
                    g.put(x, y, "3")
                elif h % 17 == 0:
                    g.put(x, y, "5")
    if variant == 1:
        # 금 간 돌
        for x, y in ((3, 5), (4, 6), (4, 7), (5, 8), (11, 1), (12, 2)):
            g.put(x, y, "2")
    return g


def stone_tile(mask, variant):
    g = stone_base(variant)
    top, right, bottom, left = mask & 1, mask & 2, mask & 4, mask & 8
    if bottom:
        for x in range(16):
            g.put(x, 15, "2")
            g.put(x, 14, "3" if g.get(x, 14) != "2" else "2")
    if left:
        for y in range(16):
            g.put(0, y, "5")
    if right:
        for y in range(16):
            g.put(15, y, "2")
            if g.get(14, y) == "4":
                g.put(14, y, "3")
    if top:
        # 이끼 덮개와 늘어진 덩굴
        for x in range(16):
            g.put(x, 0, "l" if hash2(x, 0, variant) % 3 else "G")
            g.put(x, 1, "G")
            g.put(x, 2, "g" if hash2(x, 2, variant) % 4 else "G")
            drip = hash2(x, 7, variant) % 7
            if drip == 0:
                g.put(x, 3, "g")
                g.put(x, 4, "g")
            elif drip == 1:
                g.put(x, 3, "g")
        if left:
            g.put(0, 0, "G")
        if right:
            g.put(15, 0, "G")
            g.put(15, 1, "g")
    return g


def back_tile(variant):
    # 뒤쪽 벽. 크고 어두운 벽돌, 낮은 대비
    g = Grid(16, 16, "2")
    for y in range(16):
        row = y // 8
        offset = 8 if row % 2 else 0
        for x in range(16):
            bx = (x + offset) % 16
            by = y % 8
            if by == 7 or bx == 15:
                g.put(x, y, "1")
            elif hash2(x, y, variant + 31) % 23 == 0:
                g.put(x, y, "1")
    if variant == 1:
        # 덩굴 줄기
        for y in range(16):
            x = 5 + (1 if (y // 3) % 2 else 0)
            g.put(x, y, "g")
            if y % 5 == 2:
                g.put(x + 1, y, "g")
                g.put(x - 1, y + 1, "g")
    if variant == 2:
        # 창살 낀 아치 창: 먼 하늘이 보인다
        g.layer([
            ".....111111.....",
            "....1bbbbbb1....",
            "...1bbbbbbbb1...",
            "...1bb1bb1bb1...",
            "...1bb1bb1bb1...",
            "...1bW1bb1bb1...",
            "...1bb1bb1bb1...",
            "...1bb1bb1bb1...",
            "...1111111111...",
            "..333333333333..",
            "..222222222222..",
        ], 0, 2)
    return g


def platform_tiles():
    # 원웨이 발판. 16x8, 윗면 5px 판과 끝의 받침
    mid = Grid(16, 8).layer([
        "NNNNNNNNNNNNNNNN",
        "nNnnnnnnNnnnnnnn",
        "nnnnnnnnnnnnnnnn",
        "nnn0nnnnnnn0nnnn",
        "0000000000000000",
    ])
    left = mid.copy().layer(["6", "5", "5", "5", "0", ".66", "..6"], 0, 0)
    left.layer(["5", "5"], 1, 5)
    right = mid.copy().layer(["6", "5", "5", "5", "0"], 15, 0)
    right.layer(["66.", "6.."], 13, 5)
    right.layer(["5", "5"], 14, 5)
    # 발판은 가로로 이어 깔므로 이어지는 쪽 띠를 채운다(한 칸짜리 발판은 왼쪽 끝 그림을 쓴다)
    return {
        "PlatformLeft": with_apron(left, False, True, False, False),
        "PlatformMid": with_apron(mid, False, True, False, True),
        "PlatformRight": with_apron(right, False, False, False, True),
    }


def door_sprites():
    post = Grid(3, 16)
    for y in range(16):
        post.put(0, y, "3")
        post.put(1, y, "5")
        post.put(2, y, "2")
        if y % 8 == 3:
            post.put(1, y, "6")
    slat = Grid(12, 4).layer(["666666666666", "555555555555", "444444444444", "333333333333"])
    slat_locked = Grid(12, 4).layer(["RRRRRRRRRRRR", "RRRRRRRRRRRR", "rrrrrrrrrrrr", "000000000000"])
    rim = Grid(12, 2).layer(["yyyyyyyyyyyy", "nnnnnnnnnnnn"])
    rim_locked = Grid(12, 2).layer(["oooooooooooo", "rrrrrrrrrrrr"])
    return {"DoorPost": post, "Shutter": slat, "ShutterLocked": slat_locked, "ShutterRim": rim, "ShutterRimLocked": rim_locked}


def torch_sprites():
    # 뒷벽 횃불. 불꽃 세 프레임 아래에 쇠 받침과 벽에 박은 고리가 붙는다. 불꽃 가운데는 스프라이트 안 (3.5, 4.5) 쯤이다
    flames = [
        ["...o...", "...oo..", "..oyo..", "..oyyo.", ".oyWyo.", ".oyWWo.", "..oWo.."],
        ["..o....", "..oo...", "..oyo..", ".oyyo..", ".oyWyo.", ".oWWyo.", "..oWo.."],
        ["....o..", "...o...", "..oyo..", ".oyyyo.", ".oyWyo.", ".oyWWo.", "..oWo.."],
    ]
    bracket = [".65556.", "..545..", "...4...", "...3...", "..353..", "..333..", "...2..."]
    return {"Torch": [grid_from(flame + bracket) for flame in flames]}


# 타일셋에 넣는 칸 타일. 넣는 순서가 타일 번호 순서다(고체 무늬 0·1 이 한 줄씩, 열이 mask 다)
def grid_tile_sprites():
    sprites = {}
    # 고체는 트인 쪽(mask 비트) 띠만 비워 림 라이트가 덩어리 바깥 윤곽에만 생기게 한다
    sprites["Stone"] = [
        with_apron(stone_tile(mask, variant), not mask & 1, not mask & 2, not mask & 4, not mask & 8)
        for variant in range(2)
        for mask in range(16)
    ]
    sprites["Back"] = [back_tile(v) for v in range(3)]
    # 고체 바로 밑 빈칸에 덧그리는 그림자
    shadow = Grid(16, 4)
    for y in range(4):
        for x in range(16):
            if y < 2 or (x + y) % 2 == 0:
                shadow.put(x, y, "1")
    sprites["BackShadow"] = shadow
    sprites.update(platform_tiles())
    return sprites


# ---------------------------------------------------------------------------------------------------------------
# 묶기·내보내기

def all_sprites():
    groups = {}
    groups.update(player_sprites())
    groups.update(walker_sprites())
    groups.update(turret_sprites())
    groups.update(boss_sprites())
    groups.update(projectile_sprites())
    groups.update(door_sprites())
    groups.update(torch_sprites())
    return groups


# 넣은 순서대로 왼쪽에서 오른쪽, 줄이 차면 아래 줄로 둔다(줄 높이는 그 줄에서 가장 큰 것). 스프라이트 사이와
# 아틀라스 가장자리에 SPRITE_GAP 텍셀씩 비운다
def pack(groups):
    placed = {}
    x = y = SPRITE_GAP
    row_h = 0
    for name, value in groups.items():
        frames = value if isinstance(value, list) else [value]
        rects = []
        for g in frames:
            if x + g.w + SPRITE_GAP > ATLAS_WIDTH:
                x = SPRITE_GAP
                y += row_h + SPRITE_GAP
                row_h = 0
            rects.append((x, y, g))
            x += g.w + SPRITE_GAP
            row_h = max(row_h, g.h)
        placed[name] = (isinstance(value, list), rects)
    return placed, y + row_h + SPRITE_GAP


# 타일을 넣은 순서대로 TILESET_COLUMNS 열 격자의 칸에 둔다. 그림(띠를 뺀 안쪽)은 칸 왼쪽 위에 붙인다. 돌려주는 자리는 pack 과 같은
# 꼴(띠를 포함한 Grid 의 왼쪽 위)에 타일 번호를 붙인 것이다
def pack_tileset(groups):
    placed = {}
    index = 0
    for name, value in groups.items():
        frames = value if isinstance(value, list) else [value]
        rects = []
        for g in frames:
            if g.w - 2 * g.inset > TILE_SIZE or g.h - 2 * g.inset > TILE_SIZE or g.inset > TILESET_PADDING:
                raise SystemExit(f"타일셋 {name}: {g.w - 2 * g.inset}x{g.h - 2 * g.inset}(띠 {g.inset}) 가 칸에 들어가지 않는다")
            col, row = index % TILESET_COLUMNS, index // TILESET_COLUMNS
            cx = TILESET_PADDING + col * (TILE_SIZE + TILESET_SPACING)
            cy = TILESET_PADDING + row * (TILE_SIZE + TILESET_SPACING)
            rects.append((cx - g.inset, cy - g.inset, g, index))
            index += 1
        placed[name] = (isinstance(value, list), rects)
    rows = (index + TILESET_COLUMNS - 1) // TILESET_COLUMNS
    width = 2 * TILESET_PADDING + TILESET_COLUMNS * TILE_SIZE + (TILESET_COLUMNS - 1) * TILESET_SPACING
    height = 2 * TILESET_PADDING + rows * TILE_SIZE + (rows - 1) * TILESET_SPACING
    return placed, width, height


# glows 는 {묶음 이름: {팔레트 문자: 발광 텍셀 알파}}. 그 문자 픽셀은 알파만 바꿔 쓴다
def render(placed, width, height, glows):
    img = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    pix = img.load()
    for name, (_, rects) in placed.items():
        glow = glows.get(name, {})
        for (ox, oy, g, *_) in rects:
            for yy in range(g.h):
                for xx in range(g.w):
                    ch = g.px[yy][xx]
                    if ch == ".":
                        continue
                    r, gr, b, a = PALETTE[ch][1]
                    pix[ox + xx, oy + yy] = (r, gr, b, glow.get(ch, a))
    return img


def write_layout(placed, height, tiles, tiles_width, tiles_height):
    lines = [
        "// 생성 파일이다. Tools/generate_sideview_atlas.py 가 만들고 손으로 고치지 않는다",
        "#pragma once",
        "",
        "namespace sideview::atlas {",
        "",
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
        f"inline constexpr int kWidth = {ATLAS_WIDTH};",
        f"inline constexpr int kHeight = {height};",
        "",
    ]
    for name, (is_list, rects) in placed.items():
        if is_list:
            body = ", ".join(
                f"{{{x + g.inset}, {y + g.inset}, {g.w - 2 * g.inset}, {g.h - 2 * g.inset}}}" for (x, y, g) in rects
            )
            lines.append(f"inline constexpr Sprite k{name}[{len(rects)}] = {{{body}}};")
        else:
            x, y, g = rects[0]
            lines.append(
                f"inline constexpr Sprite k{name}{{{x + g.inset}, {y + g.inset}, {g.w - 2 * g.inset}, {g.h - 2 * g.inset}}};"
            )
    lines.append("")
    lines.append("namespace palette {")
    for ch, (name, rgba) in PALETTE.items():
        if ch == ".":
            continue
        lines.append(f"inline constexpr Rgba k{name}{{{rgba[0]}, {rgba[1]}, {rgba[2]}, {rgba[3]}}};")
    lines.append("}  // namespace palette")
    lines.append("")
    lines.append("}  // namespace sideview::atlas")
    lines.append("")
    lines += [
        "namespace sideview::tileset {",
        "",
        "// 타일셋(Assets/tileset.png)의 타일. x·y·w·h 는 그림 사각형(칸 왼쪽 위부터)이고 id 는 LDtk 타일 번호(열 + 행 × kColumns)다",
        "struct Tile {",
        "    int x;",
        "    int y;",
        "    int w;",
        "    int h;",
        "    int id;",
        "};",
        "",
        f"inline constexpr int kWidth = {tiles_width};",
        f"inline constexpr int kHeight = {tiles_height};",
        f"inline constexpr int kTileSize = {TILE_SIZE};",
        f"inline constexpr int kColumns = {TILESET_COLUMNS};",
        f"inline constexpr int kPadding = {TILESET_PADDING};",
        f"inline constexpr int kSpacing = {TILESET_SPACING};",
        "",
    ]
    for name, (is_list, rects) in tiles.items():
        body = ", ".join(
            f"{{{x + g.inset}, {y + g.inset}, {g.w - 2 * g.inset}, {g.h - 2 * g.inset}, {i}}}" for (x, y, g, i) in rects
        )
        if is_list:
            lines.append(f"inline constexpr Tile k{name}[{len(rects)}] = {{{body}}};")
        else:
            lines.append(f"inline constexpr Tile k{name}{body};")
    lines.append("")
    lines.append("}  // namespace sideview::tileset")
    lines.append("")
    LAYOUT_PATH.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def write_preview(img, path, scale=4):
    levels, _ = read_glow_rule()
    preview = img.copy()
    px = preview.load()
    for y in range(preview.height):
        for x in range(preview.width):
            r, g, b, a = px[x, y]
            if 255 - levels <= a < 255:
                px[x, y] = (r, g, b, 255)
    bg = Image.new("RGBA", preview.size, (60, 60, 70, 255))
    bg.alpha_composite(preview)
    bg.resize((preview.width * scale, preview.height * scale), Image.NEAREST).save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--preview", help="확대한 미리보기 PNG 경로(타일셋 미리보기는 이름 끝에 _tileset 을 붙인다)")
    args = parser.parse_args()
    groups = all_sprites()
    tile_groups = grid_tile_sprites()
    glows = glow_alphas(set(groups) | set(tile_groups))
    placed, height = pack(groups)
    img = render(placed, ATLAS_WIDTH, height, glows)
    tiles, tiles_width, tiles_height = pack_tileset(tile_groups)
    tiles_img = render(tiles, tiles_width, tiles_height, glows)
    ATLAS_PATH.parent.mkdir(parents=True, exist_ok=True)
    img.save(ATLAS_PATH)
    tiles_img.save(TILESET_PATH)
    write_layout(placed, height, tiles, tiles_width, tiles_height)
    if args.preview:
        write_preview(img, args.preview)
        preview = Path(args.preview)
        write_preview(tiles_img, preview.with_name(preview.stem + "_tileset" + preview.suffix))
    print(f"{ATLAS_PATH.relative_to(ROOT)} ({ATLAS_WIDTH}x{height}), {TILESET_PATH.relative_to(ROOT)} "
          f"({tiles_width}x{tiles_height}), {LAYOUT_PATH.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
