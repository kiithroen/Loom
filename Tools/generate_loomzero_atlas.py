#!/usr/bin/env python3
"""LoomZero 스프라이트 아틀라스 생성기.

효과·문·횃불·무너지는 발판·부서지는 블록을 묶은 Game/LoomZero/Assets/atlas.png, 칸에 까는 타일(고체·뒷벽·그림자·발판·경사·반칸 블록·가시)을 16px 격자로 둔
Game/LoomZero/Assets/tileset.png, 둘의 사각형 표 Game/LoomZero/AtlasLayout.h 를 만든다. 타일셋은 LDtk 타일셋으로도 쓴다:
가장자리 여백(padding)과 타일 사이 간격(spacing)을 두고, 타일 번호는 열 + 행 × 열 수(LDtk 의 tileId)다.
맞은 순간 번쩍임에 쓰는 흰 실루엣 사본은 실행 때 framework::AtlasTexture 가 붙인다.
캐릭터는 여기서 그리지 않고 Aseprite 원본(Game/LoomZero/Sprites/)을 시트로 내보낸다(Tools/export_aseprite.py).
모두 오른쪽을 보고 그리며 왼쪽은 그릴 때 뒤집는다.
빛나는 픽셀(탄·꼬리·머즐 플래시·맞힌 자리 불꽃·폭발·충전 불꽃)은 SPRITE_GLOW 의 스프라이트·팔레트 문자에 발광 배율을 주면 발광 텍셀(알파 255 - n,
Framework/SpriteGlow.h)로 쓴다.

사용: python Tools/generate_loomzero_atlas.py [--preview 미리보기.png]
"""

import argparse
import math
import re
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ATLAS_PATH = ROOT / "Game" / "LoomZero" / "Assets" / "atlas.png"
TILESET_PATH = ROOT / "Game" / "LoomZero" / "Assets" / "tileset.png"
LAYOUT_PATH = ROOT / "Game" / "LoomZero" / "AtlasLayout.h"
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
    "m": ("Mint", (120, 245, 160, 255)),
    "M": ("MintLight", (225, 255, 230, 255)),
    "Y": ("YellowLight", (255, 238, 150, 255)),
}


# 빛나는 픽셀. 스프라이트 묶음 이름(all_sprites 의 키, 프레임 모두에 적용) → {팔레트 문자: 발광 배율}.
# 배율은 1 + n × kGlowStep 꼴이어야 한다
SPRITE_GLOW = {
    "Shot": {"W": 3.0, "y": 2.0, "o": 1.5},
    "ChargedShot": {"W": 3.0, "C": 2.0, "c": 1.5},
    "EnemyShot": {"W": 3.0, "k": 2.0, "r": 1.5},
    "HardShot": {"W": 3.0, "P": 2.0, "p": 1.5},
    "Explosion": {"W": 4.0, "y": 3.0, "o": 2.0, "R": 1.5},
    "Spark": {"W": 3.0, "y": 2.0, "C": 2.0},
    "Muzzle": {"W": 3.0, "y": 2.0, "o": 1.5},
    "ChargedMuzzle": {"W": 3.0, "C": 2.0, "c": 1.5},
    "ShotTrail": {"y": 2.0, "o": 1.5},
    "ChargedTrail": {"C": 2.0, "c": 1.5},
    "SaberHit": {"W": 3.0, "y": 2.0, "o": 1.5},
    "ShotHit": {"W": 3.0, "y": 2.0, "o": 1.5},
    "ChargedHit": {"W": 3.0, "C": 2.0, "c": 1.5},
    "DeflectHit": {"W": 3.0, "6": 1.5, "5": 1.5},
    "CutHit": {"W": 3.0, "k": 2.0, "r": 1.5},
    "WallSpark": {"W": 3.0, "y": 2.0, "o": 1.5},
    "Torch": {"W": 3.0, "y": 2.0, "o": 1.5},
    "VoltOrb": {"W": 3.0, "y": 2.0, "C": 2.0, "c": 1.5},
    "VoltSpark": {"W": 3.0, "y": 2.0, "C": 2.0, "c": 1.5},
    "VoltChargedShot": {"W": 3.0, "Y": 2.0, "y": 1.5},
    "VoltChargedTrail": {"Y": 2.0, "y": 1.5},
    "VoltChargedMuzzle": {"W": 3.0, "Y": 2.0, "y": 1.5},
    "VoltChargedHit": {"W": 3.0, "Y": 2.0, "y": 1.5},
    "VoltChargeSpark": {"W": 3.0, "Y": 2.0},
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


def hash2(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) & 0xFFFF


# ---------------------------------------------------------------------------------------------------------------
# 투사체·효과

# 탄·효과 그림 배율. 절차로 그리는 효과는 배율 1 기준 치수·반지름에 이 값을 곱해 그리고, 손으로 그린 격자는 이 배율에 맞춘 크기다
# (배율을 바꾸면 손으로 그린 격자도 다시 그린다). 탄 판정 반지름(tuning.json shots)은 그림과 같이 맞춘다
EFFECT_SCALE = 1.7


def sc(v):
    return v * EFFECT_SCALE


def odd(v):
    # 가운데 텍셀이 있게 배율을 곱한 크기를 홀수로 올린다
    n = int(round(sc(v)))
    return n if n % 2 else n + 1


def projectile_sprites():
    shot = [
        grid_from([
            "......ooyy....",
            "..oooyyyyWWW..",
            "ooyyyyyWWWWWW.",
            "..oooyyyyWWW..",
            "......ooyy....",
        ]),
        grid_from([
            ".......oyy....",
            ".ooooyyyyWWW..",
            "oyyyyyyWWWWWW.",
            ".ooooyyyyWWW..",
            ".......oyy....",
        ]),
    ]
    # 차지샷: 앞쪽의 둥근 빛덩이와 뒤로 끌리는 어두운 꼬리. 가운데 줄(cy)이 차지샷 꼬리(ChargedTrail)의 가운데 줄과 같은 높이다
    charged = []
    cw, ch = int(round(sc(16))), odd(11)
    cx, cy = sc(10.5), (ch - 1) // 2
    tail_end = int(cx - sc(3.5))
    for phase in range(2):
        g = Grid(cw, ch)
        for y in range(ch):
            for x in range(cw):
                d = math.hypot(x - cx, y - cy)
                if d < sc(2.2):
                    g.put(x, y, "W")
                elif d < sc(3.6):
                    g.put(x, y, "C")
                elif d < sc(5.2):
                    g.put(x, y, "c")
        for x in range(tail_end):
            t = x / tail_end
            for dy in range(-2, 3):
                if abs(dy) > (2 if t > 0.55 else 1) or g.get(x, cy + dy) != ".":
                    continue
                if hash2(x, dy, 91 + phase) % (2 if t < 0.35 else 6) == 0:
                    continue
                g.put(x, cy + dy, "c" if t > 0.6 and abs(dy) <= 1 else "b")
        charged.append(g)
    enemy = []
    es = odd(8)
    ec = (es - 1) / 2
    for phase in range(2):
        g = Grid(es, es)
        for y in range(es):
            for x in range(es):
                d = math.hypot(x - ec, y - ec)
                if d < sc(2.0 - phase * 0.4):
                    g.put(x, y, "W")
                elif d < sc(2.8):
                    g.put(x, y, "k")
                elif d < sc(3.9):
                    g.put(x, y, "r")
        enemy.append(g)
    # 베어지지 않는 적 탄(ShotKind::Hard). 둥근 분홍 탄과 한눈에 갈리게 보라색 네 갈래 가시 별로 그리고, 두 프레임이 45도씩 돈다.
    # 가운데 흰 심지는 일반 적 탄과 같은 크기라 판정 반지름(enemyShotRadius)도 같다
    hard = []
    hs = odd(12)
    hc = (hs - 1) / 2
    for phase in range(2):
        g = Grid(hs, hs)
        off = phase * math.pi / 4
        sharp = 6 if phase == 0 else 3
        for y in range(hs):
            for x in range(hs):
                dx, dy = x - hc, y - hc
                d = math.hypot(dx, dy)
                spike = max(0.0, math.cos(4 * (math.atan2(dy, dx) - off))) ** sharp
                if d < sc(1.5):
                    g.put(x, y, "W")
                elif d < sc(2.6):
                    g.put(x, y, "P")
                elif d < sc(3.2 + 2.6 * spike):
                    g.put(x, y, "p")
        hard.append(g)
    explosion = []
    xs = odd(24)
    xc = (xs - 1) / 2
    for i in range(5):
        g = Grid(xs, xs)
        t = i / 4.0
        outer = sc(4.0 + t * 7.5)
        # 첫 프레임은 가운데까지 찬 불덩이이고, 그 뒤로 가운데가 비며 고리로 퍼진다
        inner = 0.0 if i == 0 else max(0.0, outer - sc(3.0 + t * 1.5))
        for y in range(xs):
            for x in range(xs):
                d = math.hypot(x - xc, y - xc)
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
    # 버스터 충전 불꽃. 모으는 중은 노란 마름모, 다 모으면 청록 마름모다
    spark = [grid_from(["..y..", ".yWy.", "yWWWy", ".yWy.", "..y.."]),
             grid_from(["..C..", ".CWC.", "CWWWC", ".CWC.", "..C.."])]
    return {
        "Shot": shot,
        "ChargedShot": charged,
        "EnemyShot": enemy,
        "HardShot": hard,
        "Explosion": explosion,
        "Spark": spark,
    }


def buster_effect_sprites():
    """버스터 머즐 플래시와 샷 꼬리. 모두 오른쪽(쏘는 쪽)을 보고 그린다.

    머즐 플래시는 쏜 틱부터 차례로 트는 세 프레임이고, 왼쪽 끝이 버스터 끝에 닿는다. 꼬리는 오른쪽 끝이 샷 그림의 뒤끝에
    한 텍셀 겹쳐 붙고, 렌더러가 샷이 낸 자리에서 간 거리만큼 오른쪽부터 잘라 그린다. 두 프레임은 샷 그림과 같은 주기로 번갈아 반짝인다."""
    muzzle = [
        grid_from([
            "...........",
            "....o.o..o.",
            "....yWy....",
            "...yWWWy.o.",
            "..yWWWWWyo.",
            "oyWWWWWWWyy",
            "..yWWWWWyo.",
            "...yWWWy.o.",
            "....yWy....",
            "....o.o..o.",
            "...........",
        ]),
        grid_from([
            "...........",
            "...........",
            "...........",
            ".....o.....",
            "....yWo..o.",
            "..oyWWWyo..",
            "....yWo..o.",
            ".....o.....",
            "...........",
            "...........",
            "...........",
        ]),
        grid_from([
            "...........",
            "...........",
            "...........",
            "...........",
            ".....o.....",
            "....oyo....",
            ".....o.....",
            "...........",
            "...........",
            "...........",
            "...........",
        ]),
    ]
    # 차지샷 머즐: 앞으로 긴 십자 빛살과 심지(첫 프레임), 퍼지는 고리(둘째), 흩어지는 고리 조각(셋째)
    charged_muzzle = []
    mw, mh = int(round(sc(13))), odd(11)
    cx, cy = int(round(sc(4))), (mh - 1) // 2
    for i in range(3):
        g = Grid(mw, mh)
        for y in range(mh):
            for x in range(mw):
                dx, dy = x - cx, y - cy
                d = math.hypot(dx, dy)
                if i == 0:
                    if d < sc(1.6):
                        g.put(x, y, "W")
                    elif d < sc(2.9):
                        g.put(x, y, "C")
                    elif dy == 0 and -sc(2) <= dx <= sc(8):
                        g.put(x, y, "W" if dx <= sc(5) else "C")
                    elif dx == 0 and abs(dy) <= sc(5):
                        g.put(x, y, "C" if abs(dy) <= sc(3) else "c")
                    elif abs(dx) == abs(dy) and d < sc(4.4):
                        g.put(x, y, "c")
                elif i == 1:
                    if d < sc(1.2):
                        g.put(x, y, "W")
                    elif d < sc(2.0):
                        g.put(x, y, "C")
                    elif sc(3.4) <= d < sc(4.6):
                        g.put(x, y, "C" if hash2(x, y, 7) % 3 else "c")
                    elif dy == 0 and sc(5) <= dx <= sc(8):
                        g.put(x, y, "c")
                else:
                    if sc(4.4) <= d < sc(5.4) and hash2(x, y, 11) % 2 == 0:
                        g.put(x, y, "c")
                    elif d < sc(0.8):
                        g.put(x, y, "C")
        charged_muzzle.append(g)
    # 일반 샷 꼬리: 샷 쪽(오른쪽)으로 갈수록 밝고 촘촘하며 먼 쪽은 꺼져 가는 불씨다. 가운데 줄이 샷 그림의 가운데 줄과 같은 높이다
    shot_trail = [
        grid_from([
            "...........o.....",
            "......n..o..ooy..",
            "n..n.n.ooooyyyyyy",
            "........n..ooy...",
            "............o....",
        ]),
        grid_from([
            ".........o.......",
            "....n...o...ooy..",
            ".n..n..nooooyyyyy",
            "..........ooy....",
            "..............o..",
        ]),
    ]
    # 차지샷 꼬리: 샷 그림의 어두운 꼬리에서 이어지는 줄기다. 가운데 줄이 그 꼬리의 가운데 줄과 같은 높이이고,
    # 뒤로 갈수록 가늘고 성기다. 앞쪽 위아래에 밝은 부스러기가 가끔 튄다
    charged_trail = []
    width, height = int(round(sc(16))), odd(5)
    mid = (height - 1) // 2
    for phase in range(2):
        g = Grid(width, height)
        for x in range(width):
            t = (x + 1) / width
            h = hash2(x, 0, 3 + phase)
            if t > 0.35 or h % 3 == 0:
                g.put(x, mid, "C" if t > 0.5 and h % 5 == 0 else ("c" if t > 0.45 else "b"))
            for dy in (-1, 1):
                if t > 0.55 and hash2(x, dy, 3 + phase) % 3 != 0:
                    g.put(x, mid + dy, "b")
            for dy in (-2, 2):
                if t > 0.7 and hash2(x, dy, 9 + phase) % 3 == 0:
                    g.put(x, mid + dy, "b")
            for dy in (-mid, mid):
                if t > 0.6 and hash2(x, dy, 5 + phase) % 6 == 0:
                    g.put(x, mid + dy, "C")
        charged_trail.append(g)
    return {
        "Muzzle": muzzle,
        "ChargedMuzzle": charged_muzzle,
        "ShotTrail": shot_trail,
        "ChargedTrail": charged_trail,
    }


def burst(size, core, ring, rays, frame, inner, outer, edge, salt):
    """가운데에서 터지는 불꽃 한 프레임. 첫 프레임은 흰 심지·고리·십자 빛살, 둘째는 퍼지는 조각, 셋째는 끝에 남는 점이다.
    size 는 텍셀 수(홀수), 나머지 길이는 배율 1 기준이라 EFFECT_SCALE 을 곱한다."""
    g = Grid(size, size)
    c = (size - 1) / 2
    core, ring, rays = sc(core), sc(ring), sc(rays)
    for y in range(size):
        for x in range(size):
            dx, dy = x - c, y - c
            d = math.hypot(dx, dy)
            axis = dx == 0 or dy == 0
            diag = abs(dx) == abs(dy)
            if frame == 0:
                if d <= core:
                    g.put(x, y, "W")
                elif d <= ring:
                    g.put(x, y, inner)
                elif axis and d <= rays:
                    g.put(x, y, inner if d <= rays - sc(2) else outer)
                elif diag and d <= rays * 0.6:
                    g.put(x, y, outer)
            elif frame == 1:
                if d <= core * 0.5:
                    g.put(x, y, inner)
                elif rays * 0.55 <= d <= rays * 0.8 and (axis or diag or hash2(x, y, salt) % 4 == 0):
                    g.put(x, y, outer if hash2(x, y, salt + 1) % 3 else inner)
            else:
                if rays * 0.75 <= d <= rays + 0.6 and (axis or diag) and hash2(x, y, salt + 2) % 2 == 0:
                    g.put(x, y, edge)
    return g


def hit_spark_sprites():
    """맞힌 자리의 불꽃. 그림 가운데가 닿은 자리이고, 맞힌 틱부터 차례로 트는 세 프레임이다.

    세이버는 플레이어가 보는 쪽(오른쪽)으로 그리고 렌더러가 왼쪽을 뒤집는다. 샷·튕김 불꽃은 위아래·좌우가 같다."""
    shot = [burst(odd(9), 1.0, 1.6, 4.0, i, "y", "o", "o", 21) for i in range(3)]
    charged = [burst(odd(15), 1.8, 2.9, 7.0, i, "C", "c", "c", 31) for i in range(3)]
    # 세이버: 위 뒤에서 앞 아래로 긋는 2:1 계단 빛줄기. 가운데가 굵고 끝이 가늘며 가운데에 세로 빛살이 선다(첫 프레임),
    # 길고 가늘어지며 끊기는 줄기(둘째), 양 끝 조각(셋째)
    saber = []
    w, h = odd(19), odd(11)
    cx, cy = (w - 1) // 2, (h - 1) // 2
    reach = int(sc(9))
    for i in range(3):
        g = Grid(w, h)
        for dx in range(-reach, reach + 1):
            y = cy + math.floor(dx / 2 + 0.5)
            x = cx + dx
            a = abs(dx)
            keep = hash2(x, y, 41 + i) % 3 != 0
            if i == 0 and a <= sc(8):
                # 흰 심지를 노랑·주황 겹이 감싸 맞은 잡몹의 흰 번쩍임과 박하색 칼 궤적 위에서도 줄기가 보인다
                g.put(x, y, "W" if a <= sc(5) else ("y" if a <= sc(7) else "o"))
                for k, limit, bright in ((1, sc(6), sc(4)), (2, sc(4.5), sc(2.5)), (3, sc(3), -1)):
                    if a <= limit:
                        g.put(x, y - k, "y" if a <= bright else "o")
                        g.put(x, y + k, "y" if a <= bright else "o")
            elif i == 1 and a <= sc(9) and (a <= sc(4) or keep):
                g.put(x, y, "y" if a <= sc(3) else "o")
                if a <= sc(3):
                    g.put(x, y + 1, "o")
            elif i == 2 and sc(6) <= a <= sc(9) and keep:
                g.put(x, y, "o")
        for dy in range(1, int(sc(4)) + 1):
            if i == 0:
                ch = "W" if dy <= sc(1) else ("y" if dy <= sc(2) else "o")
                g.put(cx, cy - dy - 1, ch)
                g.put(cx, cy + dy + 1, ch)
            elif i == 1 and dy >= sc(3):
                g.put(cx, cy - dy - 1, "o")
                g.put(cx, cy + dy + 1, "o")
        if i == 2:
            g.put(cx, cy, "o")
        saber.append(g)
    # 튕김: 금속에 부딪힌 짧은 흰 십자(첫 프레임), 은빛 X(둘째), 흩어지는 점(셋째)
    deflect = []
    ds = odd(7)
    dc = (ds - 1) // 2
    for i in range(3):
        g = Grid(ds, ds)
        for y in range(ds):
            for x in range(ds):
                dx, dy = abs(x - dc), abs(y - dc)
                if i == 0:
                    if dx == 0 or dy == 0:
                        g.put(x, y, "W" if max(dx, dy) < dc else "6")
                    elif dx == dy == int(round(sc(2))):
                        g.put(x, y, "6")
                elif i == 1:
                    if dx == dy:
                        g.put(x, y, "W" if dx <= 1 else ("5" if dx <= sc(2) else "6"))
                elif dx == dy and dx >= dc - 1 and hash2(x, y, 13) % 2 == 0 or (dx == dy == dc):
                    g.put(x, y, "5")
        deflect.append(g)
    return {
        "SaberHit": saber,
        "ShotHit": shot,
        "ChargedHit": charged,
        "DeflectHit": deflect,
    }


def dust_sprites():
    """플레이어 움직임 먼지. 맞힌 자리 불꽃처럼 생긴 틱부터 차례로 트는 세 프레임이다. 모두 오른쪽을 보는 플레이어 기준으로 그린다.

    대시·착지 먼지는 그림 아래끝 가운데가 발밑에 온다. 대시 먼지는 발 뒤(왼쪽)로 피어오르고, 착지 먼지는 좌우로 퍼진다.
    벽 먼지·불꽃은 그림 왼쪽 아래 끝이 벽에 닿은 발에 오고(벽이 왼쪽), 벽 반대쪽 위로 튄다. 흙먼지는 빛나지 않고 벽 불꽃만 빛난다.
    덩이 자리·반지름은 배율 1 기준으로 그림 아래끝(벽 먼지는 왼쪽 아래 끝, 대시·착지 먼지는 아래끝 가운데)에서 잰다."""
    def puff(g, cx, cy, r, salt, thin):
        # 둥근 먼지 덩이. 왼쪽 위가 밝고 아래가 어둡다. thin 이면 가장자리 고리만 듬성듬성 남겨 흩어지는 모습이다
        for y in range(g.h):
            for x in range(g.w):
                d = math.hypot(x - cx, (y - cy) * 1.15)
                if d > r + 0.35:
                    continue
                if thin and (d < r - sc(1.3) or hash2(x, y, salt) % 3 == 0):
                    continue
                k = (y - cy) * 0.8 - (x - cx) * 0.4
                g.put(x, y, "6" if k < -r * 0.3 else ("5" if k < r * 0.4 else "4"))

    def puff_at(g, ox, up, r, salt, thin, center=True):
        # ox: 가운데(center) 또는 왼쪽 끝에서 잰 가로 자리, up: 아래끝에서 잰 높이
        base = (g.w - 1) / 2 if center else 0.0
        puff(g, base + sc(ox), g.h - sc(up), sc(r), salt, thin)

    dash = []
    for i in range(3):
        g = Grid(odd(17), int(round(sc(9))))
        # 큰 덩이는 발 뒤에서 피어올라 뒤로 밀리고, 작은 덩이가 더 뒤에 남는다
        puff_at(g, 1 - i * 1.5, 3.0 + i * 0.6, 2.6 + i * 0.8, 51 + i, i == 2)
        if i >= 1:
            puff_at(g, -3 - i * 1.5, 2.4 + i * 0.3, 1.6 + i * 0.5, 61 + i, i == 2)
        dash.append(g)
    land = []
    for i in range(3):
        g = Grid(odd(27), int(round(sc(7))))
        for side in (-1, 1):
            puff_at(g, side * (4 + i * 3), 2.4 + i * 0.5, 2.2 + i * 0.6, 71 + i + side, i == 2)
        land.append(g)
    kick = []
    for i in range(3):
        g = Grid(int(round(sc(11))), int(round(sc(13))))
        puff_at(g, 2.0 + i * 1.3, 4.0 + i * 1.4, 2.4 + i * 0.7, 81 + i, i == 2, center=False)
        kick.append(g)
    wall_spark = [
        grid_from([
            ".........",
            ".....o...",
            "....y....",
            "...y.....",
            "..yo.....",
            ".yo......",
            "WWo......",
            ".o.......",
            ".........",
        ]),
        grid_from([
            "......o..",
            ".....y...",
            "....o....",
            ".........",
            "..o......",
            ".........",
            ".o.......",
            ".........",
            ".........",
        ]),
        grid_from([
            "........o",
            ".........",
            "......o..",
            ".........",
            ".........",
            ".........",
            ".........",
            ".........",
            ".........",
        ]),
    ]
    return {
        "DashDust": dash,
        "LandDust": land,
        "WallKickDust": kick,
        "WallSpark": wall_spark,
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


def crumble_sprites():
    """무너지는 발판. 원웨이 발판과 같은 16x8 칸 조각(왼쪽 끝·가운데·오른쪽 끝)을 가로로 이어 깐다. 받침 없는 낡은 판자에 금이 가고
    윗면 귀퉁이가 떨어져 나갔고 밑면이 들쭉날쭉하다. 이어지는 쪽 띠를 채워 이음매에 림 라이트가 생기지 않게 한다"""
    mid = Grid(16, 8).layer([
        "oooooo.ooooooooo",
        "nonn0nnnnonnn0nn",
        "nnnn0nnnnnnn0nnn",
        "nnn0nnnnnnnnn0nn",
        "000.0000000.0000",
        "0..........0....",
    ])
    left = mid.copy().layer(["0", "0", "0", "0", "."], 0, 0)
    left.layer(["o", "n", "n", "0"], 1, 0)
    right = mid.copy().layer(["0", "0", "0", "0", "."], 15, 0)
    right.layer(["o", "n", "n", "0"], 14, 0)
    return {
        "CrumbleLeft": with_apron(left, False, True, False, False),
        "CrumbleMid": with_apron(mid, False, True, False, True),
        "CrumbleRight": with_apron(right, False, False, False, True),
    }


def breakable_sprites():
    """부서지는 벽·블록. 칸마다 한 장씩 까는 16x16 돌 블록이다. 고체 타일과 같은 돌 색이지만 벽돌 줄눈 대신 블록 하나의 테두리(위·왼쪽 밝게,
    아래·오른쪽 어둡게)를 두르고, 위에서 아래로 꺾이며 내려가는 굵은 금과 떨어져 나간 귀퉁이로 부술 수 있는 블록임을 보인다. 블록끼리도 테두리가
    보여야 하므로 띠를 채우지 않는다"""
    g = Grid(16, 16, "4")
    for i in range(16):
        g.put(i, 0, "5")
        g.put(0, i, "5")
        g.put(i, 15, "2")
        g.put(15, i, "2")
        g.put(i, 14, "3")
        g.put(14, i, "3")
    g.put(0, 15, "3")
    g.put(15, 0, "3")
    g.put(1, 1, "6")
    for x in range(2, 14):
        for y in range(2, 14):
            h = hash2(x, y, 53)
            if h % 13 == 0:
                g.put(x, y, "3")
            elif h % 19 == 0:
                g.put(x, y, "5")
    # 윗변에서 아랫변까지 꺾이며 내려가는 굵은 금과 옆으로 뻗은 잔금(어두운 틈에 밝은 깨진 모서리)
    crack = [
        (6, 1), (6, 2), (7, 3), (7, 4), (8, 5), (8, 6), (7, 7), (7, 8), (8, 9), (9, 10), (9, 11), (10, 12), (10, 13),
        (9, 6), (10, 6), (11, 7), (12, 7), (13, 8),
        (6, 8), (5, 9), (4, 9), (3, 10),
        (9, 12), (8, 13),
    ]
    for x, y in crack:
        g.put(x, y, "1")
    for x, y in ((5, 2), (6, 4), (7, 5), (6, 7), (8, 10), (9, 13), (10, 7), (12, 8), (5, 8), (3, 9)):
        g.put(x, y, "5")
    # 떨어져 나간 오른쪽 위·왼쪽 아래 귀퉁이
    g.put(14, 1, "3")
    g.put(13, 1, "3")
    g.put(14, 2, "3")
    g.put(1, 13, "3")
    g.put(1, 12, "3")
    g.put(2, 13, "3")
    return {"BreakableWall": with_apron(g, False, False, False, False)}


def volt_sprites():
    """전기 적 탄(ShotLook::Volt). 보스 1 전격 사냥꾼이 쏜다. 둘 다 청록과 노랑으로 그려 분홍·보라인 기본 적 탄과 갈린다.

    VoltOrb 는 베어지는 일반 탄(ShotKind::Normal)이다. 흰 심지와 노란 고리를 청록 테가 두르고, 네 갈래 짧은 번개가 밖으로 튄다.
    두 프레임은 번개 갈래가 45도씩 돌며 지직거린다. 심지 크기는 기본 적 탄과 같아 판정 반지름(enemyShotRadius)과 맞는다.
    VoltSpark 는 베어지지 않는 낮은 탄(ShotKind::Hard)으로, 바닥을 따라가는 전기 파동과 착지 불꽃이다. 탄 가운데는 바닥보다 판정 반지름만큼
    위에 있으므로(ShootLow) 아래 두 줄은 비워 바닥에 묻히게 둔다. 가운데가 높고 끝이 들쭉날쭉한 불꽃 띠로, 밑동은 흰색·노랑이고 위로 갈수록
    청록이며 두 프레임은 기둥 높이가 달라 일렁인다"""
    orb = []
    os_ = odd(8)
    oc = (os_ - 1) / 2
    for phase in range(2):
        g = Grid(os_, os_)
        off = phase * math.pi / 4
        for y in range(os_):
            for x in range(os_):
                dx, dy = x - oc, y - oc
                d = math.hypot(dx, dy)
                if d < sc(1.5):
                    g.put(x, y, "W")
                elif d < sc(2.3):
                    g.put(x, y, "y")
                elif d < sc(3.0):
                    g.put(x, y, "C")
                elif d < sc(4.3):
                    # 갈래마다 반지름을 따라 좌우로 꺾이는 번개. 끝으로 갈수록 가늘다
                    ang = math.atan2(dy, dx) - off
                    bend = 0.35 * math.sin(d * 2.1 + phase * 1.7)
                    near = min(abs(math.remainder(ang - k * math.pi / 2 - bend, 2 * math.pi)) for k in range(4))
                    if near * d < 1.1:
                        g.put(x, y, "y" if d < sc(3.6) else "c")
        orb.append(g)
    spark = []
    sw, sh = odd(9), odd(6)
    scx = (sw - 1) / 2
    base = sh - 3  # 바닥 바로 위 줄
    for phase in range(2):
        g = Grid(sw, sh)
        for x in range(sw):
            t = abs(x - scx) / (scx + 0.5)
            # 가운데가 높은 불꽃 띠. 기둥 높이를 프레임마다 다른 잡음으로 들쭉날쭉하게 한다
            height = (1.0 - t * t) * (base + 0.5) + (hash2(x, phase, 71) % 5 - 2) * 0.8
            height = max(1.0, min(float(base + 1), height))
            for i in range(int(round(height))):
                frac = i / height
                if frac > 0.55 and hash2(x, i + 9 * phase, 29) % 4 == 0:
                    continue
                if frac < 0.35 and t < 0.35:
                    ch = "W"
                elif frac < 0.55:
                    ch = "y"
                elif frac < 0.85:
                    ch = "C"
                else:
                    ch = "c"
                g.put(x, base - i, ch)
        spark.append(g)
    return {"VoltOrb": orb, "VoltSpark": spark}


def bolt(g, x0, y0, x1, y1, ch, seed, kinks=2, jag=1.0, only_empty=False):
    """(x0, y0) 에서 (x1, y1) 로 가는 꺾인 번개 줄기. 사이를 kinks + 1 마디로 나눠 마디 끝을 진행 방향의 수직으로 jag 텍셀 안에서
    엇갈려 비튼다(seed 로 정해지는 결정적 잡음). only_empty 면 빈 텍셀에만 찍는다."""
    length = math.hypot(x1 - x0, y1 - y0)
    if length < 1e-6:
        return
    nx, ny = -(y1 - y0) / length, (x1 - x0) / length
    points = [(x0, y0)]
    for k in range(1, kinks + 1):
        t = k / (kinks + 1)
        side = 1 if (k + seed) % 2 else -1
        amount = jag * (0.6 + 0.4 * (hash2(k, seed, 83) % 3) / 2)
        points.append((x0 + (x1 - x0) * t + nx * side * amount, y0 + (y1 - y0) * t + ny * side * amount))
    points.append((x1, y1))
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        steps = max(1, int(math.ceil(max(abs(bx - ax), abs(by - ay)))))
        for i in range(steps + 1):
            t = i / steps
            x, y = int(round(ax + (bx - ax) * t)), int(round(ay + (by - ay) * t))
            if not only_empty or g.get(x, y) == ".":
                g.put(x, y, ch)


def volt_charged_sprites():
    """Volt 속성 칩을 끼우고 쏜 차지샷(Shot::element)의 그림. 차지샷·꼬리·머즐 플래시·맞힌 자리 불꽃·다 모은 충전 불꽃마다 기본 차지샷 그림과
    같은 크기·가운데 줄로 그려 렌더러가 속성만 보고 바꿔 끼운다. 청록 없이 흰 심지·옅은 노랑·황동으로 그리고 꺾인 번개 가시로 전기를 보인다.

    VoltChargedShot 은 둥근 빛덩이 둘레에 짧은 번개 가시가 튀고(두 프레임이 갈래 각도를 바꿔 지직거린다) 뒤로 꺾인 줄기가 끌린다.
    VoltChargedTrail 은 오른쪽 끝이 가운데 줄에 닿는 지그재그 번개다. VoltChargeSpark 는 다 모은 충전 불꽃(Spark 둘째 프레임) 대신 쓰는
    작은 번개 조각이다. VoltChip 은 HUD 의 끼운 칩 아이콘(어두운 칩 판에 노란 번개)이고 빛나지 않는다."""
    # 차지샷: ChargedShot 과 같은 캔버스·가운데
    shots = []
    cw, ch = int(round(sc(16))), odd(11)
    cx, cy = sc(10.5), (ch - 1) // 2
    tail_end = int(cx - sc(3.5))
    for phase in range(2):
        g = Grid(cw, ch)
        for y in range(ch):
            for x in range(cw):
                d = math.hypot(x - cx, y - cy)
                if d < sc(2.2):
                    g.put(x, y, "W")
                elif d < sc(3.5):
                    g.put(x, y, "Y")
                elif d < sc(4.4):
                    g.put(x, y, "y")
        # 둘레 번개 가시. 뒤쪽(꼬리 방향)은 비워 꼬리와 섞이지 않게 한다
        for k in range(5):
            ang = -math.pi * 0.62 + k * math.pi * 0.31 + phase * math.pi * 0.15
            r0, r1 = sc(3.6), sc(5.6)
            bolt(g, cx + math.cos(ang) * r0, cy + math.sin(ang) * r0, cx + math.cos(ang) * r1, cy + math.sin(ang) * r1,
                 "Y" if k % 2 == 0 else "y", 7 * k + phase, kinks=1, jag=1.0)
        # 뒤로 끌리는 꺾인 줄기. 빛덩이 쪽이 밝다
        last = (cx - sc(3.6), cy)
        x = last[0]
        seg = 0
        while x > 0:
            nx_ = max(0.0, x - sc(1.9))
            ny_ = cy + ((1 if (seg + phase) % 2 else -1) * (1 + hash2(seg, phase, 97) % 2) if nx_ > 0 else 0)
            t = nx_ / tail_end
            bolt(g, last[0], last[1], nx_, ny_, "y" if t > 0.55 else "o", seg + 11 * phase, kinks=0, only_empty=True)
            last = (nx_, ny_)
            x = nx_
            seg += 1
        shots.append(g)

    # 꼬리: ChargedTrail 과 같은 캔버스·가운데 줄
    trails = []
    width, height = int(round(sc(16))), odd(5)
    mid = (height - 1) // 2
    for phase in range(2):
        g = Grid(width, height)
        x = float(width - 1)
        last = (x, float(mid))
        seg = 0
        while x > 0:
            nx_ = max(0.0, x - sc(2.0) - hash2(seg, phase, 53) % 2)
            amp = 1 + hash2(seg, phase, 59) % (mid - 1)
            ny_ = mid + (amp if (seg + phase) % 2 == 0 else -amp)
            t = (nx_ + 1) / width
            # 먼 쪽 마디는 가끔 끊겨 꺼져 가는 줄기로 보인다
            if t > 0.3 or hash2(seg, phase, 61) % 2 == 0:
                bolt(g, last[0], last[1], nx_, ny_, "Y" if t > 0.6 else ("y" if t > 0.3 else "o"), seg + 5 * phase, kinks=0)
            last = (nx_, float(ny_))
            x = nx_
            seg += 1
        # 앞쪽 줄기 곁에 튀는 부스러기
        for xx in range(width):
            t = (xx + 1) / width
            for dy in (-mid, mid):
                if t > 0.55 and hash2(xx, dy, 67 + phase) % 9 == 0 and g.get(xx, mid + dy) == ".":
                    g.put(xx, mid + dy, "y")
        trails.append(g)

    # 머즐 플래시: ChargedMuzzle 과 같은 캔버스·버스터 끝
    muzzles = []
    mw, mh = int(round(sc(13))), odd(11)
    mx, my = int(round(sc(4))), (mh - 1) // 2
    for i in range(3):
        g = Grid(mw, mh)
        for y in range(mh):
            for x in range(mw):
                dx, dy = x - mx, y - my
                d = math.hypot(dx, dy)
                if i == 0:
                    if d < sc(1.6):
                        g.put(x, y, "W")
                    elif d < sc(2.9):
                        g.put(x, y, "Y")
                    elif dy == 0 and -sc(2) <= dx <= sc(8):
                        g.put(x, y, "W" if dx <= sc(5) else "Y")
                elif i == 1:
                    if d < sc(1.2):
                        g.put(x, y, "W")
                    elif d < sc(2.0):
                        g.put(x, y, "Y")
                    elif sc(3.4) <= d < sc(4.6):
                        g.put(x, y, "Y" if hash2(x, y, 17) % 3 else "y")
                else:
                    if sc(4.4) <= d < sc(5.4) and hash2(x, y, 19) % 2 == 0:
                        g.put(x, y, "y")
                    elif d < sc(0.8):
                        g.put(x, y, "Y")
        if i == 0:
            # 앞 위·앞 아래·위·아래로 갈라지는 번개
            for k, ang in enumerate((-1.0, 1.0, -1.75, 1.75)):
                r1 = sc(6.0 if abs(ang) < 1.5 else 5.0)
                bolt(g, mx + math.cos(ang) * sc(2.0), my + math.sin(ang) * sc(2.0), mx + math.cos(ang) * r1, my + math.sin(ang) * r1,
                     "Y" if k < 2 else "y", 23 + k, kinks=2, jag=1.0)
        elif i == 1:
            for k, ang in enumerate((-0.9, 0.9)):
                bolt(g, mx + math.cos(ang) * sc(5.0), my + math.sin(ang) * sc(5.0), mx + math.cos(ang) * sc(7.0),
                     my + math.sin(ang) * sc(7.0), "y", 29 + k, kinks=1, jag=0.8)
        muzzles.append(g)

    # 맞힌 자리 불꽃: ChargedHit 과 같은 크기. 터지는 고리에 사방으로 갈라지는 번개를 얹는다
    hits = []
    hs = odd(15)
    hc = (hs - 1) / 2
    for i in range(3):
        g = burst(hs, 1.8, 2.9, 7.0, i, "Y", "y", "y", 37)
        if i == 0:
            for k in range(4):
                ang = math.pi / 4 + k * math.pi / 2
                bolt(g, hc + math.cos(ang) * sc(2.4), hc + math.sin(ang) * sc(2.4), hc + math.cos(ang) * sc(6.6),
                     hc + math.sin(ang) * sc(6.6), "W" if k % 2 == 0 else "Y", 41 + k, kinks=2, jag=1.2)
        elif i == 1:
            for k in range(4):
                ang = k * math.pi / 2 + 0.4
                bolt(g, hc + math.cos(ang) * sc(4.2), hc + math.sin(ang) * sc(4.2), hc + math.cos(ang) * sc(6.4),
                     hc + math.sin(ang) * sc(6.4), "Y", 47 + k, kinks=1, jag=0.8)
        hits.append(g)

    spark = grid_from(["..WY.", ".WY..", "YWWWY", "..YW.", ".YW.."])
    chip = grid_from([
        ".0000000.",
        "0bbbbbbb0",
        "0b111yyb0",
        "0b11yy1b0",
        "0b1yyyyb0",
        "0b11yy1b0",
        "0b1yy11b0",
        "0bbbbbbb0",
        ".0000000.",
    ])
    return {
        "VoltChargedShot": shots,
        "VoltChargedTrail": trails,
        "VoltChargedMuzzle": muzzles,
        "VoltChargedHit": hits,
        "VoltChargeSpark": spark,
        "VoltChip": chip,
    }


def surface_top_row(left, right):
    """왼쪽 변 높이 left 와 오른쪽 변 높이 right(칸 아랫변에서 잰 픽셀)를 잇는 빗면 아래가 고체인 칸에서 열 x 의 첫 고체 줄을
    돌려주는 함수. 픽셀 가운데가 그 열 가운데의 빗면 높이 이하면 고체다. 45도 빗면은 픽셀 가운데를 지나므로 이끼 첫 줄이 발 높이이고,
    2:1 빗면은 픽셀 가운데를 지나지 않아 열마다 고체 픽셀 수가 빗면 아래 넓이와 같다"""
    def top(x):
        surface = left + (right - left) * (x + 0.5) / TILE_SIZE
        return next(y for y in range(TILE_SIZE + 1) if y == TILE_SIZE or TILE_SIZE - 0.5 - y <= surface)
    return top


def moss_surface_tile(stone, top_row, moss_u, seed):
    # stone 에서 열마다 top_row(x) 줄부터 아래만 남기고, 그 열 윗면부터 고체 윗면과 같은 이끼 덮개(세 줄과 가끔 늘어진 한 줄)를 얹는다.
    # 덮개 무늬는 moss_u(x) 로 고르므로 거울상 타일은 moss_u 를 뒤집어 무늬도 거울상이 된다
    g = Grid(TILE_SIZE, TILE_SIZE)
    for x in range(TILE_SIZE):
        top = top_row(x)
        u = moss_u(x)
        for y in range(top, TILE_SIZE):
            depth = y - top
            ch = stone.get(x, y)
            if depth == 0:
                ch = "l" if hash2(u, 0, seed) % 3 else "G"
            elif depth == 1:
                ch = "G"
            elif depth == 2:
                ch = "g" if hash2(u, 2, seed) % 4 else "G"
            elif depth == 3 and hash2(u, 7, seed) % 7 == 0:
                ch = "g"
            g.put(x, y, ch)
    return g


def slope_tile(up_right):
    # 45도 바닥 경사. 빗면 아래 삼각형만 돌이고, 빗면을 따라 이끼 덮개를 얹는다
    left, right = (0, TILE_SIZE) if up_right else (TILE_SIZE, 0)
    return moss_surface_tile(stone_base(0), surface_top_row(left, right), lambda x: x if up_right else 15 - x, 3)


def gentle_slope_tile(up_right, high):
    # 2:1 완만한 경사. 아래 칸(high 거짓)은 낮은 쪽 0 에서 반칸까지, 위 칸은 반칸에서 칸 높이 전체까지 오른다. 이끼 무늬는 두 칸을 이은
    # 빗면을 따라 고르므로 아래 칸 다음에 위 칸을 두면 한 언덕으로 이어진다
    half = TILE_SIZE // 2
    low, high_edge = (half, TILE_SIZE) if high else (0, half)
    left, right = (low, high_edge) if up_right else (high_edge, low)
    along = TILE_SIZE if high else 0
    return moss_surface_tile(
        stone_base(0), surface_top_row(left, right), lambda x: along + (x if up_right else 15 - x), 5
    )


def half_block_tile(left_open, right_open):
    # 반칸 블록. 아래 반칸이 돌이고 평평한 윗면에 이끼 덮개를 얹는다. 트인 옆은 고체 칸(stone_tile)처럼 왼쪽은 밝은 줄, 오른쪽은 어두운
    # 줄을 긋고 덮개 귀퉁이를 바꾼다. 막힌 옆은 이웃 칸으로 이어지므로 아무것도 긋지 않는다
    half = TILE_SIZE // 2
    stone = stone_base(0)
    for y in range(half, TILE_SIZE):
        if left_open:
            stone.put(0, y, "5")
        if right_open:
            stone.put(15, y, "2")
            if stone.get(14, y) == "4":
                stone.put(14, y, "3")
    g = moss_surface_tile(stone, lambda x: half, lambda x: x, 7)
    if left_open:
        g.put(0, half, "G")
    if right_open:
        g.put(15, half, "G")
        g.put(15, half + 1, "g")
    return g


def spike_tiles():
    # 가시. 위로 솟은 것을 먼저 그리고 나머지 방향은 돌려 만든다. 은색 뿔 넷이 쇠판 위에 선다. 뿔은 뒷벽(어두운 남색)과 갈리도록
    # 밝은 은색 끝과 어두운 옆면을 쓴다. 쇠판 쪽(받침)이 이웃 고체에 닿고 뿔이 이어 서는 좌우도 이웃 가시로 이어지므로 그 세 쪽 띠를 채운다
    up = Grid(TILE_SIZE, TILE_SIZE)
    for i in range(4):
        for y in range(12):
            row = ".W5." if y == 0 else (".65." if y < 6 else "6554")
            for dx, ch in enumerate(row):
                if ch != ".":
                    up.put(i * 4 + dx, y, ch)
    up.layer([
        "6666666666666666",
        "5555555555555555",
        "4444444444444444",
        "3333333333333333",
    ], 0, 12)
    for x in (2, 6, 10, 14):
        up.put(x, 13, "W")
        up.put(x, 14, "3")
    size = TILE_SIZE
    px = up.px

    def made(pick):
        g = Grid(size, size)
        for y in range(size):
            for x in range(size):
                g.px[y][x] = pick(x, y)
        return g

    down = made(lambda x, y: px[size - 1 - y][x])
    left = made(lambda x, y: px[x][y])
    right = made(lambda x, y: px[size - 1 - x][y])
    # 순서는 위·아래·왼쪽·오른쪽을 가리키는 것이다. 띠는 (위, 오른쪽, 아래, 왼쪽) 순서로 받침과 좌우(뿔이 늘어선 쪽)를 채운다
    return [
        with_apron(up, False, True, True, True),
        with_apron(down, True, True, False, True),
        with_apron(left, True, True, True, False),
        with_apron(right, True, False, True, True),
    ]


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
    # 경사는 아래와 높은 쪽 변이 고체로 이어진다고 보고 그 두 쪽 띠를 채운다
    sprites["SlopeUpRight"] = with_apron(slope_tile(True), False, True, True, False)
    sprites["SlopeUpLeft"] = with_apron(slope_tile(False), False, False, True, True)
    # 완만한 경사도 아래와 높은 쪽 변을 채우고, 위 칸은 낮은 쪽 반칸 높이 변(아래 칸이나 반칸 블록으로 이어진다)도 채운다
    sprites["GentleUpRightLow"] = with_apron(gentle_slope_tile(True, False), False, True, True, False)
    sprites["GentleUpRightHigh"] = with_apron(gentle_slope_tile(True, True), False, True, True, True)
    sprites["GentleUpLeftLow"] = with_apron(gentle_slope_tile(False, False), False, False, True, True)
    sprites["GentleUpLeftHigh"] = with_apron(gentle_slope_tile(False, True), False, True, True, True)
    # 반칸 블록 변형 번호는 (왼쪽이 트임 ? 1 : 0) | (오른쪽이 트임 ? 2 : 0) 이다. 트인 옆만 띠를 비우고 아래는 늘 채운다
    sprites["HalfBlock"] = [
        with_apron(half_block_tile(i & 1, i & 2), False, not i & 2, True, not i & 1) for i in range(4)
    ]
    # 가시는 기존 타일 번호가 밀리지 않게 맨 뒤에 둔다
    sprites["Spike"] = spike_tiles()
    return sprites


# ---------------------------------------------------------------------------------------------------------------
# 묶기·내보내기

def cut_sprites():
    """베어 지운 적 탄의 불꽃(적 탄 색, 세 프레임)이다. 위아래·좌우가 같다."""
    return {"CutHit": [burst(odd(7), 0.8, 1.2, 3.0, i, "k", "r", "r", 61) for i in range(3)]}


def steam_sprites():
    """확정 딜 타임 숨 고르기 김. 몸 위로 피어오르며 커지는 네 프레임이다(빛나지 않는다). 가운데를 맞춰 그린다.
    둥근 원 넷을 겹친 속이 찬 뭉게 덩이이고, 흰색 몸에 아래쪽 가장자리만 은색으로 그늘진다. 마지막 프레임은 가장자리를 듬성듬성 비워 흩어지는 모습이다."""
    frames = []
    size = odd(10)
    c = (size - 1) / 2
    # (가운데에서의 가로·세로 자리, 반지름) 비율. 반지름 r 에 곱한다
    lobes = ((0.0, 0.25, 0.72), (-0.45, 0.2, 0.52), (0.45, 0.22, 0.52), (0.08, -0.32, 0.58))
    for i, r in enumerate((2.2, 3.2, 4.0, 4.6)):
        g = Grid(size, size)
        rr = sc(r)
        for y in range(size):
            for x in range(size):
                # 겹친 원 가운데 이 텍셀이 가장 깊이 든 정도(1 이면 원 가운데, 0 이면 둘레)
                depth = max(1.0 - math.hypot(x - c - lx * rr, y - c - ly * rr) / (lr * rr + 0.35) for lx, ly, lr in lobes)
                if depth < 0.0:
                    continue
                if i == 3 and depth < 0.3 and hash2(x, y, 97) % 3 == 0:
                    continue
                # 아래쪽 둘레는 은색 그늘이다
                g.put(x, y, "6" if depth < 0.35 and y > c + rr * 0.15 else "W")
        frames.append(g)
    return {"Steam": frames}


def all_sprites():
    groups = {}
    groups.update(projectile_sprites())
    groups.update(buster_effect_sprites())
    groups.update(hit_spark_sprites())
    groups.update(dust_sprites())
    groups.update(door_sprites())
    groups.update(torch_sprites())
    # 뒤에 붙여 앞 스프라이트의 자리를 바꾸지 않는다
    groups.update(cut_sprites())
    groups.update(crumble_sprites())
    groups.update(breakable_sprites())
    groups.update(volt_sprites())
    groups.update(steam_sprites())
    groups.update(volt_charged_sprites())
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
        "// 생성 파일이다. Tools/generate_loomzero_atlas.py 가 만들고 손으로 고치지 않는다",
        "#pragma once",
        "",
        "namespace loomzero::atlas {",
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
    lines.append("}  // namespace loomzero::atlas")
    lines.append("")
    lines += [
        "namespace loomzero::tileset {",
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
    lines.append("}  // namespace loomzero::tileset")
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
