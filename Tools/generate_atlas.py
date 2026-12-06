#!/usr/bin/env python3
"""지하묘지 제한 팔레트(20색+투명) 기반 512x512 스프라이트 아틀라스 생성기.

왼쪽 위 256x256 은 16x16 셀 스프라이트이고, 나머지 빈자리에는 atlas_fx 가 연출 스프라이트를 채우며 영역 표 헤더(AtlasFx.h)를 쓴다.
"""

from pathlib import Path
from PIL import Image

import atlas_fx

CELL = 16
COLS = 32
ROWS = 32
WIDTH = COLS * CELL
HEIGHT = ROWS * CELL

# 20색 지하묘지 제한 팔레트 (+ 투명 '.')
PALETTE = {
    ".": (0, 0, 0, 0),
    # 어둠/석재 (6)
    "0": (14, 15, 23, 255),     # #0e0f17 가장 어두운 먹색
    "1": (27, 29, 43, 255),     # #1b1d2b 깊은 밤색
    "2": (38, 41, 60, 255),     # #26293c 바닥 어둠
    "3": (59, 64, 89, 255),     # #3b4059 석재 중간
    "4": (88, 96, 126, 255),    # #58607e 석재 밝음
    "5": (132, 143, 168, 255),  # #848fa8 석재 하이라이트
    # 뼈/철/피부 (3)
    "w": (194, 201, 214, 255),  # #c2c9d6 뼈/강철
    "W": (242, 244, 248, 255),  # #f2f4f8 순백 하이라이트
    "s": (232, 183, 150, 255),  # #e8b796 피부/살구
    # 영웅/파랑/마법 (3)
    "b": (40, 84, 140, 255),    # #28548c 파랑 어둠
    "B": (74, 144, 217, 255),   # #4a90d9 파랑 밝음
    "c": (126, 232, 250, 255),  # #7ee8fa 마법 청록
    # 나무/경고/금 (3)
    "n": (140, 82, 48, 255),    # #8c5230 나무/가죽
    "o": (217, 138, 54, 255),   # #d98a36 주황/경고
    "g": (245, 212, 81, 255),   # #f5d451 금색
    # 슬라임/초록 (2)
    "e": (45, 122, 77, 255),    # #2d7a4d 초록 어둠
    "E": (94, 201, 110, 255),   # #5ec96e 초록 밝음
    # 피/위험/보스/자주 (3)
    "r": (122, 30, 56, 255),    # #7a1e38 검붉음
    "R": (217, 56, 72, 255),    # #d93848 선홍/위험
    "p": (168, 78, 201, 255),   # #a84ec9 보스 자주
}


def make_grid(w=CELL, h=CELL, fill="."):
    return [[fill for _ in range(w)] for _ in range(h)]


def put(grid, x, y, ch):
    if 0 <= y < len(grid) and 0 <= x < len(grid[0]):
        grid[y][x] = ch


def rect(grid, x, y, w, h, ch):
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            put(grid, xx, yy, ch)


def stamp_lines(grid, ox, oy, lines):
    for dy, row in enumerate(lines):
        for dx, ch in enumerate(row):
            if ch != " ":
                put(grid, ox + dx, oy + dy, ch)


def blit(atlas, cell_col, cell_row, grid):
    ox = cell_col * CELL
    oy = cell_row * CELL
    for y, row in enumerate(grid):
        for x, ch in enumerate(row):
            atlas.putpixel((ox + x, oy + y), PALETTE[ch])


def draw_floor_tiles(atlas):
    # 0..3: 바닥 4변형
    for variant in range(4):
        g = make_grid(fill="1")
        # 은은한 석판 이음새
        for x in range(CELL):
            put(g, x, 0, "2")
            put(g, x, 8, "2")
        for y in range(0, 8):
            put(g, 0, y, "2")
        for y in range(8, 16):
            put(g, 8, y, "2")
        if variant == 1:
            put(g, 4, 4, "3")
            put(g, 5, 4, "2")
            put(g, 12, 12, "3")
        elif variant == 2:
            put(g, 3, 11, "0")
            put(g, 4, 12, "0")
            put(g, 11, 3, "2")
            put(g, 12, 3, "3")
        elif variant == 3:
            put(g, 6, 3, "2")
            put(g, 13, 10, "3")
            put(g, 2, 13, "0")
        blit(atlas, variant, 0, g)

    # 4: 벽 상단 (어두운 석재 + 테두리)
    g = make_grid(fill="2")
    rect(g, 1, 1, 14, 14, "3")
    rect(g, 2, 2, 12, 2, "4")
    for x in range(0, 16, 4):
        put(g, x, 7, "2")
    for x in range(2, 16, 4):
        put(g, x, 12, "2")
    blit(atlas, 4, 0, g)

    # 5: 남쪽 노출 벽면 (입체감 있는 벽돌 면)
    g = make_grid(fill="2")
    rect(g, 0, 0, 16, 3, "4")
    rect(g, 0, 3, 16, 10, "3")
    rect(g, 0, 13, 16, 3, "1")
    for x in range(0, 16, 8):
        rect(g, x + 1, 4, 6, 3, "4")
        rect(g, x + 1, 9, 6, 3, "2")
    put(g, 3, 5, "5")
    put(g, 11, 5, "5")
    blit(atlas, 5, 0, g)

    # 6: 기둥
    g = make_grid(fill="1")
    rect(g, 2, 1, 12, 14, "0")
    rect(g, 3, 2, 10, 4, "5")
    rect(g, 4, 3, 8, 2, "w")
    rect(g, 3, 6, 10, 7, "3")
    rect(g, 4, 7, 3, 5, "4")
    rect(g, 3, 13, 10, 2, "2")
    blit(atlas, 6, 0, g)

    # 7: 열린 수평 문 / 8: 잠긴 수평 문
    for locked in (False, True):
        g = make_grid(fill="1")
        rect(g, 0, 2, 16, 12, "2")
        rect(g, 1, 3, 14, 10, "0")
        if not locked:
            rect(g, 2, 4, 12, 8, "1")
            rect(g, 2, 3, 12, 1, "g")
            rect(g, 2, 12, 12, 1, "g")
        else:
            rect(g, 2, 4, 12, 8, "n")
            for bx in (3, 7, 11):
                rect(g, bx, 3, 2, 10, "5")
                put(g, bx, 4, "w")
            rect(g, 6, 7, 4, 3, "g")
        blit(atlas, 8 if locked else 7, 0, g)

    # 9: 열린 수직 문 / 10: 잠긴 수직 문
    for locked in (False, True):
        g = make_grid(fill="1")
        rect(g, 2, 0, 12, 16, "2")
        rect(g, 3, 1, 10, 14, "0")
        if not locked:
            rect(g, 4, 2, 8, 12, "1")
            rect(g, 3, 2, 1, 12, "g")
            rect(g, 12, 2, 1, 12, "g")
        else:
            rect(g, 4, 2, 8, 12, "n")
            for by in (3, 7, 11):
                rect(g, 3, by, 10, 2, "5")
                put(g, 4, by, "w")
            rect(g, 7, 6, 3, 4, "g")
        blit(atlas, 10 if locked else 9, 0, g)

    # 11..13: 가시 함정 (Retracted, Warning, Active)
    for phase in range(3):
        g = make_grid(fill="1")
        rect(g, 1, 1, 14, 14, "0")
        rect(g, 2, 2, 12, 12, "2")
        for sy in (4, 10):
            for sx in (4, 10):
                if phase == 0:
                    rect(g, sx, sy, 2, 2, "3")
                elif phase == 1:
                    rect(g, sx, sy, 2, 2, "o")
                    put(g, sx, sy, "g")
                else:
                    rect(g, sx - 1, sy, 4, 3, "4")
                    rect(g, sx, sy - 2, 2, 4, "w")
                    put(g, sx, sy - 3, "W")
                    put(g, sx + 1, sy - 3, "W")
        if phase == 1:
            for i in range(2, 14):
                put(g, i, 2, "o")
                put(g, i, 13, "o")
                put(g, 2, i, "o")
                put(g, 13, i, "o")
        blit(atlas, 11 + phase, 0, g)

    # 14: 유물 받침대
    g = make_grid(fill=".")
    rect(g, 3, 3, 10, 11, "0")
    rect(g, 4, 2, 8, 4, "5")
    rect(g, 5, 3, 6, 2, "w")
    rect(g, 4, 6, 8, 6, "3")
    rect(g, 5, 7, 2, 4, "4")
    rect(g, 3, 12, 10, 2, "2")
    blit(atlas, 14, 0, g)

    # 15: 스폰 마법진
    g = make_grid(fill=".")
    for x, y in [(6, 3), (7, 3), (8, 3), (9, 3), (4, 5), (11, 5), (3, 7), (12, 7),
                 (3, 8), (12, 8), (4, 10), (11, 10), (6, 12), (7, 12), (8, 12), (9, 12)]:
        put(g, x, y, "r")
    put(g, 7, 7, "R")
    put(g, 8, 8, "R")
    blit(atlas, 15, 0, g)


def draw_player(atlas):
    # Row 1: 하(0..3), 상(4..7), 좌(8..11), 사망(12), 그림자(14)
    down_idle = [
        "....00000000....",
        "...0bbbbbbbb0...",
        "..0bBBBBBBBBb0..",
        "..0bssssssssb0..",
        "..0bs0WssW0sb0..",
        "..0bssssssssb0..",
        "...00bbbbbb00...",
        "..0bbBBBBBBbb0..",
        "..0bBbbggbbBb0..",
        "..0bBbbbbbbBb0..",
        "..00nBBBBBBn00..",
        "...0nnnnnnnn0...",
        "....0bb00bb0....",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    down_walk = list(down_idle)
    down_walk[12] = "...0bb0..0bb0..."
    down_walk[13] = "...0nn0...0nn0.."
    down_walk[14] = "....00.....00..."

    down_atk = list(down_idle)
    down_atk[9] = "..0bBbbbbbbBb0.."
    down_atk[10] = "..00nBBBBBBn0w0."
    down_atk[11] = "...0nnnnnnnn0W0."
    down_atk[12] = "....0bb00bb00W0."
    down_atk[13] = "....0nn00nn0.0.."

    down_guard = list(down_idle)
    down_guard[7] = "..0bbBBBBBBbb0.."
    down_guard[8] = "..0bBwwwwwwBb0.."
    down_guard[9] = "..0bBwggggwBb0.."
    down_guard[10] = "..00nwBBBBwn00.."
    down_guard[11] = "...00wwwwww00..."

    up_idle = [
        "....00000000....",
        "...0bbbbbbbb0...",
        "..0bBBBBBBBBb0..",
        "..0bBBBBBBBBb0..",
        "..0bBBBBBBBBb0..",
        "..0bbbbbbbbbb0..",
        "...00bbbbbb00...",
        "..0bbBBBBBBbb0..",
        "..0bBBBBBBBBb0..",
        "..0bBbbbbbbBb0..",
        "..00nBBBBBBn00..",
        "...0nnnnnnnn0...",
        "....0bb00bb0....",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    up_walk = list(up_idle)
    up_walk[12] = "...0bb0..0bb0..."
    up_walk[13] = "...0nn0...0nn0.."

    up_atk = list(up_idle)
    up_atk[0] = "....000000000W0."
    up_atk[1] = "...0bbbbbbbb0W0."
    up_atk[2] = "..0bBBBBBBBBb0w."

    up_guard = list(up_idle)
    up_guard[6] = "...00bbbbbb00..."
    up_guard[7] = "..0bbBBBBBBbb0.."

    left_idle = [
        "....00000000....",
        "...0bbbbbbbb0...",
        "..0bBBBBBBBBb0..",
        "..0bssssssbbb0..",
        "..0bs0Wsssbbb0..",
        "..0bssssssbbb0..",
        "...00bbbbbb00...",
        "...0bbBBBBbb0...",
        "...0bBgggBBb0...",
        "...0bBbbbbBb0...",
        "...00nBBBBn00...",
        "....0nnnnnn0....",
        "....0bb00bb0....",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    left_walk = list(left_idle)
    left_walk[12] = "...0bb0..0bb0..."
    left_walk[13] = "...0nn0...0nn0.."

    left_atk = list(left_idle)
    left_atk[8] = "0WWw0bBgggBBb0.."
    left_atk[9] = ".0000bBbbbbBb0.."

    left_guard = list(left_idle)
    left_guard[7] = "..000bbBBBBbb0.."
    left_guard[8] = ".0wg0bBgggBBb0.."
    left_guard[9] = ".0wg0bBbbbbBb0.."
    left_guard[10] = "..0000nBBBBn00.."

    dead = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "....0000........",
        "...0bbbb000000..",
        "..0bssssbbbbbb0.",
        "..0bBBBBBBBBbb0.",
        "...00nnnnnnbb00.",
        ".....00000000...",
        "................",
        "................",
        "................",
    ]

    shadow = make_grid()
    rect(shadow, 4, 11, 8, 3, "0")
    rect(shadow, 5, 10, 6, 1, "0")
    rect(shadow, 5, 14, 6, 1, "0")

    frames = [
        down_idle, down_walk, down_atk, down_guard,
        up_idle, up_walk, up_atk, up_guard,
        left_idle, left_walk, left_atk, left_guard,
        dead,
    ]
    for col, lines in enumerate(frames):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 1, g)
    blit(atlas, 14, 1, shadow)


def draw_slime(atlas):
    # Row 2: 앞대각(0..2), 뒤대각(3..5), 기절(6), 사망(7)
    front_idle = [
        "................",
        "................",
        "................",
        ".....000000.....",
        "...00eeeeee00...",
        "..0eEEEEEEEEe0..",
        "..0eEEWEEWEEe0..",
        ".0eEEEEEEEEEEe0.",
        ".0eEE0EEEE0EEe0.",
        ".0eEEEEEEEEEEe0.",
        ".0eeeeeeeeeeee0.",
        "..00eeeeeeee00..",
        "....00000000....",
        "................",
        "................",
        "................",
    ]
    front_move = [
        "................",
        "................",
        "......0000......",
        "....00eeee00....",
        "...0eEEEEEEe0...",
        "..0eEEWEEWEEe0..",
        "..0eEEEEEEEEe0..",
        "..0eE0EEEE0Ee0..",
        "..0eEEEEEEEEe0..",
        "...0eeeeeeee0...",
        "...00eeeeee00...",
        ".....000000.....",
        "................",
        "................",
        "................",
        "................",
    ]
    front_tele = [
        "................",
        "................",
        "................",
        ".....000000.....",
        "...00oooooo00...",
        "..0oEEEEEEEEo0..",
        "..0oEEWEEWEEo0..",
        ".0oEEgEEEEgEEo0.",
        ".0oEEREEEEREEo0.",
        ".0oEEEEEEEEEEo0.",
        ".0oooooooooooo0.",
        "..00oooooooo00..",
        "....00000000....",
        "................",
        "................",
        "................",
    ]
    back_idle = [
        "................",
        "................",
        "................",
        ".....000000.....",
        "...00eeeeee00...",
        "..0eEEEEEEEEe0..",
        "..0eEEEEEEEEe0..",
        ".0eEEEEEEEEEEe0.",
        ".0eeeeeeeeeeee0.",
        ".0eeeeeeeeeeee0.",
        ".0eeeeeeeeeeee0.",
        "..00eeeeeeee00..",
        "....00000000....",
        "................",
        "................",
        "................",
    ]
    back_move = list(front_move)
    back_move[5] = "..0eEEEEEEEEe0.."
    back_move[7] = "..0eeeeeeeeee0.."
    back_tele = list(front_tele)
    back_tele[6] = "..0oEEEEEEEEo0.."
    back_tele[7] = ".0oEEEEEEEEEEo0."
    back_tele[8] = ".0oeeeeeeeeeeo0."

    stun = list(front_idle)
    stun[6] = "..0eEEcEEcEEe0.."
    stun[8] = ".0eEE0EEEE0EEe0."

    dead = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "...0000000000...",
        "..0eeeeeeeeee0..",
        ".0eEEeeeeeeEEe0.",
        "..000000000000..",
        "................",
        "................",
        "................",
        "................",
    ]

    for col, lines in enumerate([front_idle, front_move, front_tele, back_idle, back_move, back_tele, stun, dead]):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 2, g)


def draw_archer(atlas):
    # Row 3: 해골 궁수 앞대각(0..2), 뒤대각(3..5), 기절(6), 사망(7)
    front_idle = [
        "....00000000....",
        "...0pppppppp0...",
        "..0pwwwwwwwwp0..",
        "..0pw0WwwW0wp0..",
        "..0pwwwwwwwwp0..",
        "...00ww00ww00...",
        "..0pppppppppp0..",
        "..0pnnnnnnnnp0..",
        "..0pnpwwwwpnp0..",
        "..0nppppppppn0..",
        "..0n0pppppp0n0..",
        "...00wwwwww00...",
        "....0ww00ww0....",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    front_move = list(front_idle)
    front_move[12] = "...0ww0..0ww0..."
    front_move[13] = "...0nn0...0nn0.."

    front_aim = list(front_idle)
    front_aim[7] = "..0pnnnnnnnnp0o."
    front_aim[8] = "..0pnWWWWWWpnoR."
    front_aim[9] = "..0nppppppppn0o."

    back_idle = [
        "....00000000....",
        "...0pppppppp0...",
        "..0pppppppppp0..",
        "..0pppppppppp0..",
        "..0pppppppppp0..",
        "...00pppppp00...",
        "..0ppnnnnnnpp0..",
        "..0ppnwwwwnpp0..",
        "..0pppppppppp0..",
        "..0pppppppppp0..",
        "...00pppppp00...",
        "...00wwwwww00...",
        "....0ww00ww0....",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    back_move = list(back_idle)
    back_move[12] = "...0ww0..0ww0..."
    back_move[13] = "...0nn0...0nn0.."
    back_aim = list(back_idle)
    back_aim[7] = "..0ppnwwwwnpp0o."
    back_aim[8] = "..0pppppppppp0R."

    stun = list(front_idle)
    stun[3] = "..0pwcWwwWcw00.."

    dead = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "....0000........",
        "...0wwww000000..",
        "..0pw0w0pppppp0.",
        "..0pwwwwpppppp0.",
        "...00nnnnnn000..",
        ".....000000.....",
        "................",
        "................",
        "................",
    ]

    for col, lines in enumerate([front_idle, front_move, front_aim, back_idle, back_move, back_aim, stun, dead]):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 3, g)


def draw_knight(atlas):
    # Row 4: 해골 기사 앞대각(0..3), 뒤대각(4..7), 기절(8), 사망(9)
    front_idle = [
        "....00000000....",
        "...0555555550...",
        "..05wwwwwwww50..",
        "..05w0RwwR0w50..",
        "..05wwwwwwww50..",
        "...0055555500...",
        "..055wwwwww550..",
        ".05w55555555w50.",
        ".05w55wwww55w50.",
        ".05w55555555w50.",
        "..005555555500..",
        "...0055555500...",
        "....05500550....",
        "....04400440....",
        ".....00..00.....",
        "................",
    ]
    front_move = list(front_idle)
    front_move[12] = "...0550..0550..."
    front_move[13] = "...0440...0440.."

    front_windup = list(front_idle)
    front_windup[1] = "...05555555500W."
    front_windup[2] = "..05wwwwwwww50W."
    front_windup[3] = "..05w0RwwR0w50w."

    front_slash = list(front_idle)
    front_slash[8] = ".05w55wwww55w0W0"
    front_slash[9] = ".05w55555555w0W0"
    front_slash[10] = "..005555555500w0"

    back_idle = [
        "....00000000....",
        "...0555555550...",
        "..055555555550..",
        "..055555555550..",
        "..055555555550..",
        "...0055555500...",
        "..055555555550..",
        ".05555555555550.",
        ".05555555555550.",
        ".05555555555550.",
        "..005555555500..",
        "...0055555500...",
        "....05500550....",
        "....04400440....",
        ".....00..00.....",
        "................",
    ]
    back_move = list(back_idle)
    back_move[12] = "...0550..0550..."
    back_move[13] = "...0440...0440.."
    back_windup = list(back_idle)
    back_windup[1] = "...05555555500W."
    back_windup[2] = "..055555555550W."
    back_slash = list(back_idle)
    back_slash[8] = ".0555555555550W0"
    back_slash[9] = ".0555555555550W0"

    stun = list(front_idle)
    stun[3] = "..05wcRwwRc500.."

    dead = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "....0000........",
        "...05555000000..",
        "..05w0R05555550.",
        "..05wwww5555550.",
        "...00444444000..",
        ".....000000.....",
        "................",
        "................",
        "................",
    ]

    frames = [
        front_idle, front_move, front_windup, front_slash,
        back_idle, back_move, back_windup, back_slash,
        stun, dead,
    ]
    for col, lines in enumerate(frames):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 4, g)


def draw_boss(atlas):
    # Row 5~6: 32x32 보스 (2x2 셀).
    # (0,5) P1 Idle, (2,5) P1 Move, (4,5) P1 Atk,
    # (6,5) P2 Idle, (8,5) P2 Move, (10,5) P2 Atk, (12,5) Groggy, (14,5) Dead
    def make_boss(phase2=False, move=False, attack=False, groggy=False, dead=False):
        g = make_grid(32, 32, ".")
        body = "r" if phase2 else "p"
        trim = "R" if phase2 else "g"
        eye = "W" if phase2 else "c"
        if dead:
            rect(g, 5, 18, 22, 8, "0")
            rect(g, 6, 19, 20, 6, "3")
            rect(g, 8, 20, 16, 4, body)
            rect(g, 11, 16, 10, 5, "w")
            rect(g, 13, 18, 2, 2, "0")
            rect(g, 17, 18, 2, 2, "0")
            return g

        # 왕관 / 뿔
        rect(g, 10, 2, 12, 4, "0")
        rect(g, 11, 3, 2, 2, trim)
        rect(g, 15, 2, 2, 3, trim)
        rect(g, 19, 3, 2, 2, trim)

        # 해골 머리
        rect(g, 9, 5, 14, 9, "0")
        rect(g, 10, 6, 12, 7, "w")
        rect(g, 12, 8, 2, 2, "0")
        rect(g, 18, 8, 2, 2, "0")
        put(g, 12, 8, "c" if groggy else eye)
        put(g, 18, 8, "c" if groggy else eye)
        rect(g, 13, 11, 6, 1, "4")

        # 어깨 갑옷 & 망토
        rect(g, 4, 13, 24, 12, "0")
        rect(g, 5, 14, 22, 10, body)
        rect(g, 5, 14, 5, 4, "5")
        rect(g, 22, 14, 5, 4, "5")
        rect(g, 10, 15, 12, 8, "3")
        rect(g, 14, 16, 4, 6, trim)

        # 팔 / 무기
        arm_y = 16 if not attack else 13
        rect(g, 2, arm_y, 3, 8, "0")
        rect(g, 3, arm_y + 1, 1, 6, "w")
        rect(g, 27, arm_y, 3, 8, "0")
        rect(g, 28, arm_y + 1, 1, 6, "W" if attack else "w")

        # 하단
        leg_offset = 1 if move else 0
        rect(g, 9 - leg_offset, 25, 5, 4, "0")
        rect(g, 10 - leg_offset, 25, 3, 3, "4")
        rect(g, 18 + leg_offset, 25, 5, 4, "0")
        rect(g, 19 + leg_offset, 25, 3, 3, "4")
        return g

    configs = [
        (0, dict(phase2=False)),
        (2, dict(phase2=False, move=True)),
        (4, dict(phase2=False, attack=True)),
        (6, dict(phase2=True)),
        (8, dict(phase2=True, move=True)),
        (10, dict(phase2=True, attack=True)),
        (12, dict(phase2=False, groggy=True)),
        (14, dict(phase2=True, dead=True)),
    ]
    for base_col, kwargs in configs:
        g32 = make_boss(**kwargs)
        for dy in range(2):
            for dx in range(2):
                sub = [row[dx * CELL : (dx + 1) * CELL] for row in g32[dy * CELL : (dy + 1) * CELL]]
                blit(atlas, base_col + dx, 5 + dy, sub)


def draw_items_and_hud(atlas):
    # Row 7: 유물 5종(0..4), 화살(5), 반사 화살(6), 검기(7), 채운 하트(8), 빈 하트(9)
    relics = [
        # 0: HeartVessel
        [
            "................",
            "................",
            "....000..000....",
            "...0RRR00RRR0...",
            "..0RWRRRRRRRR0..",
            "..0RRRRRRRRRR0..",
            "..0RRRRRRRRRR0..",
            "...0RRRRRRRR0...",
            "....0RRRRRR0....",
            ".....0RRRR0.....",
            "......0RR0......",
            ".......00.......",
            "................",
            "................",
            "................",
            "................",
        ],
        # 1: KeenEdge
        [
            "................",
            "...........000..",
            "..........0WW0..",
            ".........0WWw0..",
            "........0WWw0...",
            ".......0WWw0....",
            "......0WWw0.....",
            ".....0WWw0......",
            "...00gWW0.......",
            "..0gggw0........",
            "...0ng0.........",
            "..0n0...........",
            "..00............",
            "................",
            "................",
            "................",
        ],
        # 2: SwiftBoots
        [
            "................",
            "................",
            "......00000.....",
            ".....0EEEEe0....",
            ".....0EeeEe0....",
            ".....0EeeEe0....",
            "....0eEEEEe0....",
            "...0eEEEEEE0....",
            "..0eEEEEEEE0....",
            "..0nnnnnnnn0....",
            "...00000000.....",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 3: AegisCrest
        [
            "................",
            "...0000000000...",
            "..0gggggggggg0..",
            "..0gBBBBBBBBg0..",
            "..0gBBWWWWBBg0..",
            "..0gBBWWWWBBg0..",
            "..0gBBBBBBBBg0..",
            "...0gBBBBBBg0...",
            "....0gBBBBg0....",
            ".....0gBBg0.....",
            "......0gg0......",
            ".......00.......",
            "................",
            "................",
            "................",
            "................",
        ],
        # 4: VampiricFang
        [
            "................",
            ".....000000.....",
            "....0pppppp0....",
            "...0pWWWWWWp0...",
            "...0pWWppWWp0...",
            "....0pWppWp0....",
            "....0pWppWp0....",
            ".....0WppW0.....",
            ".....0R..R0.....",
            ".....00..00.....",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
    ]
    for col, lines in enumerate(relics):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 7, g)

    # 10..14: 신규 유물 5종 (PrismShield, ShockBuckler, IronBoots, ShadowCloak, CrushingGauntlet)
    new_relics = [
        # 10: PrismShield
        [
            "................",
            "...0000000000...",
            "..0cccccccccc0..",
            "..0cWWWWWWWWc0..",
            "..0cWBcWWcBWc0..",
            "..0cWBWWWWBWc0..",
            "..0cWWWWWWWWc0..",
            "...0cBBBBBBc0...",
            "....0cBBBBc0....",
            ".....0cBBc0.....",
            "......0cc0......",
            ".......00.......",
            "................",
            "................",
            "................",
            "................",
        ],
        # 11: ShockBuckler
        [
            "................",
            "....00000000....",
            "...0gggggggg0...",
            "..0gWooooooWg0..",
            "..0goWWWWWWog0..",
            "..0goWWggWWog0..",
            "..0goWWWWWWog0..",
            "..0gWooooooWg0..",
            "...0gggggggg0...",
            "....00000000....",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 12: IronBoots
        [
            "................",
            "......00000.....",
            ".....0wwww40....",
            ".....0wWWw40....",
            ".....0wwww40....",
            "....04wwww40....",
            "...04wwwwww0....",
            "..04wwwwwww0....",
            "..0333333330....",
            "...00000000.....",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 13: ShadowCloak
        [
            "................",
            ".....000000.....",
            "....0pppppp0....",
            "...0p111111p0...",
            "...0p1pp111p0...",
            "..0p11111111p0..",
            "..0p11111111p0..",
            "..0p1p111p11p0..",
            "...0000000000...",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 14: CrushingGauntlet
        [
            "................",
            "....0000000.....",
            "...0RRRRRRR0....",
            "..0RWwWWWWwR0...",
            "..0RwwwwwwwR0...",
            "..0RwwwwwwwR0...",
            "...0RwwwwwR0....",
            "...0rRRRRRr0....",
            "....0rrrrr0.....",
            ".....00000......",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
    ]
    for idx, lines in enumerate(new_relics):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, 10 + idx, 7, g)


def draw_floor2_and_3_tiles(atlas):
    # Row 10: 2층 침수 동굴 타일셋 (0..3 바닥, 4 벽 상, 5 벽 남, 6 기둥, 7..8 물 2프레임, 9 계단)
    for variant in range(4):
        g = make_grid(fill="1")
        for x in range(CELL):
            put(g, x, 0, "b")
            put(g, x, 8, "b")
        for y in range(0, 8):
            put(g, 0, y, "b")
        for y in range(8, 16):
            put(g, 8, y, "b")
        if variant == 1:
            put(g, 4, 4, "e")
            put(g, 5, 4, "E")
        elif variant == 2:
            put(g, 11, 3, "e")
            put(g, 12, 4, "b")
        elif variant == 3:
            put(g, 3, 12, "e")
            put(g, 13, 11, "b")
        blit(atlas, variant, 10, g)

    # 벽 상단 / 남쪽 / 기둥
    g = make_grid(fill="b")
    rect(g, 1, 1, 14, 14, "e")
    rect(g, 2, 2, 12, 2, "E")
    blit(atlas, 4, 10, g)

    g = make_grid(fill="b")
    rect(g, 0, 0, 16, 3, "E")
    rect(g, 0, 3, 16, 10, "e")
    rect(g, 0, 13, 16, 3, "1")
    blit(atlas, 5, 10, g)

    g = make_grid(fill="1")
    rect(g, 2, 1, 12, 14, "e")
    rect(g, 3, 2, 10, 4, "E")
    blit(atlas, 6, 10, g)

    # 물 2프레임 (col 7, 8)
    for f in range(2):
        g = make_grid(fill="b")
        for y in range(2, 15, 4):
            ox = (f * 3 + y) % 5
            rect(g, ox, y, 5, 1, "B")
            rect(g, (ox + 7) % 12, y + 1, 3, 1, "c")
        blit(atlas, 7 + f, 10, g)

    # 계단 (col 9)
    g = make_grid(fill="0")
    rect(g, 1, 1, 14, 14, "2")
    for step in range(4):
        rect(g, 2 + step * 2, 2 + step * 3, 12 - step * 2, 2, "5" if step % 2 == 0 else "4")
    blit(atlas, 9, 10, g)

    # Row 11: 3층 심연 성소 타일셋 (0..3 바닥, 4 벽 상, 5 벽 남, 6 기둥, 7..8 용암 2프레임)
    for variant in range(4):
        g = make_grid(fill="0")
        for x in range(CELL):
            put(g, x, 0, "r")
            put(g, x, 8, "r")
        for y in range(0, 8):
            put(g, 0, y, "r")
        for y in range(8, 16):
            put(g, 8, y, "r")
        if variant == 1:
            put(g, 5, 5, "r")
            put(g, 12, 12, "o")
        elif variant == 2:
            put(g, 3, 11, "r")
        elif variant == 3:
            put(g, 13, 4, "r")
        blit(atlas, variant, 11, g)

    g = make_grid(fill="0")
    rect(g, 1, 1, 14, 14, "r")
    rect(g, 2, 2, 12, 2, "R")
    blit(atlas, 4, 11, g)

    g = make_grid(fill="0")
    rect(g, 0, 0, 16, 3, "R")
    rect(g, 0, 3, 16, 10, "r")
    rect(g, 0, 13, 16, 3, "0")
    blit(atlas, 5, 11, g)

    g = make_grid(fill="0")
    rect(g, 2, 1, 12, 14, "r")
    rect(g, 3, 2, 10, 4, "R")
    blit(atlas, 6, 11, g)

    for f in range(2):
        g = make_grid(fill="R")
        for y in range(1, 15, 4):
            ox = (f * 4 + y) % 6
            rect(g, ox, y, 4, 2, "o")
            put(g, (ox + 2) % 15, y, "g")
        blit(atlas, 7 + f, 11, g)


def draw_new_relics_and_skill(atlas):
    # Row 7 col 5..8: 신규 유물 4종, col 9: 스킬 아이콘
    colors = [("c", "B"), ("R", "o"), ("g", "o"), ("c", "W"), ("R", "g")]
    for i, (hi, lo) in enumerate(colors):
        g = make_grid()
        rect(g, 4, 3, 8, 10, "0")
        rect(g, 5, 4, 6, 8, lo)
        rect(g, 6, 5, 4, 5, hi)
        put(g, 7, 6, "W")
        blit(atlas, 5 + i, 7, g)


def draw_simple_mob(atlas, col_start, row, body, hi, eye):
    for c in range(8):
        g = make_grid()
        bob = 1 if (c % 2 == 1) else 0
        rect(g, 3, 4 + bob, 10, 9 - bob, "0")
        rect(g, 4, 5 + bob, 8, 7 - bob, body)
        rect(g, 5, 5 + bob, 6, 3, hi)
        if c < 4:  # 앞
            put(g, 5, 8 + bob, eye)
            put(g, 10, 8 + bob, eye)
        blit(atlas, col_start + c, row, g)


def draw_new_bosses(atlas):
    # Row 14~15: MireHydra (col 0..7, 32x32) & AbyssalLord (col 8..15, 32x32)
    specs = [(0, "e", "E", "g"), (8, "p", "R", "c")]
    for col_base, body, hi, eye in specs:
        for f in range(4):
            ox = (col_base + f * 2) * CELL
            oy = 14 * CELL
            g = make_grid(32, 32)
            bob = 1 if (f % 2 == 1) else 0
            rect(g, 6, 6 + bob, 20, 22 - bob, "0")
            rect(g, 7, 7 + bob, 18, 20 - bob, body)
            rect(g, 9, 8 + bob, 14, 6, hi)
            rect(g, 10, 14 + bob, 3, 3, eye)
            rect(g, 19, 14 + bob, 3, 3, eye)
            for y, row_px in enumerate(g):
                for x, ch in enumerate(row_px):
                    atlas.putpixel((ox + x, oy + y), PALETTE[ch])

    # 5: 화살 (오른쪽 방향)
    arrow = make_grid()
    rect(arrow, 3, 7, 8, 2, "w")
    rect(arrow, 10, 6, 3, 4, "R")
    put(arrow, 13, 7, "W")
    put(arrow, 13, 8, "W")
    rect(arrow, 2, 6, 2, 1, "o")
    rect(arrow, 2, 9, 2, 1, "o")
    blit(atlas, 5, 7, arrow)

    # 6: 반사 화살 (금빛)
    ref_arrow = make_grid()
    rect(ref_arrow, 3, 7, 8, 2, "W")
    rect(ref_arrow, 10, 6, 3, 4, "g")
    put(ref_arrow, 13, 7, "W")
    put(ref_arrow, 13, 8, "W")
    rect(ref_arrow, 2, 6, 2, 1, "c")
    rect(ref_arrow, 2, 9, 2, 1, "c")
    blit(atlas, 6, 7, ref_arrow)

    # 7: 검기 (오른쪽 방향 초승달)
    beam = make_grid()
    for y in range(4, 12):
        put(beam, 9, y, "c")
        put(beam, 10, y, "W")
    for y in range(5, 11):
        put(beam, 11, y, "c")
    put(beam, 7, 3, "B")
    put(beam, 8, 4, "B")
    put(beam, 8, 11, "B")
    put(beam, 7, 12, "B")
    blit(atlas, 7, 7, beam)

    # 8: 채운 하트 / 9: 빈 하트 (상단 좌측 7x6 기준)
    heart_mask = [
        ".00.00.",
        "0RR0RR0",
        "0WRRRR0",
        ".0RRR0.",
        "..0R0..",
        "...0...",
    ]
    for col, empty in ((8, False), (9, True)):
        g = make_grid()
        for y, row in enumerate(heart_mask):
            for x, ch in enumerate(row):
                if ch == ".":
                    continue
                if empty:
                    put(g, x, y, "0" if ch == "0" else "2")
                else:
                    put(g, x, y, ch)
        blit(atlas, col, 7, g)

    # 10..14: 신규 유물 5종 (PrismShield, ShockBuckler, IronBoots, ShadowCloak, CrushingGauntlet)
    new_relics = [
        # 10: PrismShield
        [
            "................",
            "...0000000000...",
            "..0cccccccccc0..",
            "..0cWWWWWWWWc0..",
            "..0cWBcWWcBWc0..",
            "..0cWBWWWWBWc0..",
            "..0cWWWWWWWWc0..",
            "...0cBBBBBBc0...",
            "....0cBBBBc0....",
            ".....0cBBc0.....",
            "......0cc0......",
            ".......00.......",
            "................",
            "................",
            "................",
            "................",
        ],
        # 11: ShockBuckler
        [
            "................",
            "....00000000....",
            "...0gggggggg0...",
            "..0gWooooooWg0..",
            "..0goWWWWWWog0..",
            "..0goWWggWWog0..",
            "..0goWWWWWWog0..",
            "..0gWooooooWg0..",
            "...0gggggggg0...",
            "....00000000....",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 12: IronBoots
        [
            "................",
            "......00000.....",
            ".....0wwww40....",
            ".....0wWWw40....",
            ".....0wwww40....",
            "....04wwww40....",
            "...04wwwwww0....",
            "..04wwwwwww0....",
            "..0333333330....",
            "...00000000.....",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 13: ShadowCloak
        [
            "................",
            ".....000000.....",
            "....0pppppp0....",
            "...0p111111p0...",
            "...0p1pp111p0...",
            "..0p11111111p0..",
            "..0p11111111p0..",
            "..0p1p111p11p0..",
            "...0000000000...",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
        # 14: CrushingGauntlet
        [
            "................",
            "....0000000.....",
            "...0RRRRRRR0....",
            "..0RWwWWWWwR0...",
            "..0RwwwwwwwR0...",
            "..0RwwwwwwwR0...",
            "...0RwwwwwR0....",
            "...0rRRRRRr0....",
            "....0rrrrr0.....",
            ".....00000......",
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
        ],
    ]
    for idx, lines in enumerate(new_relics):
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, 10 + idx, 7, g)


def draw_floor2_and_3_tiles(atlas):
    # Row 10: 2층 침수 동굴 타일셋 (0..3 바닥, 4 벽 상, 5 벽 남, 6 기둥, 7..8 물 2프레임, 9 계단)
    for variant in range(4):
        g = make_grid(fill="1")
        for x in range(CELL):
            put(g, x, 0, "b")
            put(g, x, 8, "b")
        for y in range(0, 8):
            put(g, 0, y, "b")
        for y in range(8, 16):
            put(g, 8, y, "b")
        if variant == 1:
            put(g, 4, 4, "e")
            put(g, 5, 4, "E")
        elif variant == 2:
            put(g, 11, 3, "e")
            put(g, 12, 4, "b")
        elif variant == 3:
            put(g, 3, 12, "e")
            put(g, 13, 11, "b")
        blit(atlas, variant, 10, g)

    # 벽 상단 / 남쪽 / 기둥
    g = make_grid(fill="b")
    rect(g, 1, 1, 14, 14, "e")
    rect(g, 2, 2, 12, 2, "E")
    blit(atlas, 4, 10, g)

    g = make_grid(fill="b")
    rect(g, 0, 0, 16, 3, "E")
    rect(g, 0, 3, 16, 10, "e")
    rect(g, 0, 13, 16, 3, "1")
    blit(atlas, 5, 10, g)

    g = make_grid(fill="1")
    rect(g, 2, 1, 12, 14, "e")
    rect(g, 3, 2, 10, 4, "E")
    blit(atlas, 6, 10, g)

    # 물 2프레임 (col 7, 8)
    for f in range(2):
        g = make_grid(fill="b")
        for y in range(2, 15, 4):
            ox = (f * 3 + y) % 5
            rect(g, ox, y, 5, 1, "B")
            rect(g, (ox + 7) % 12, y + 1, 3, 1, "c")
        blit(atlas, 7 + f, 10, g)

    # 계단 (col 9)
    g = make_grid(fill="0")
    rect(g, 1, 1, 14, 14, "2")
    for step in range(4):
        rect(g, 2 + step * 2, 2 + step * 3, 12 - step * 2, 2, "5" if step % 2 == 0 else "4")
    blit(atlas, 9, 10, g)

    # Row 11: 3층 심연 성소 타일셋 (0..3 바닥, 4 벽 상, 5 벽 남, 6 기둥, 7..8 용암 2프레임)
    for variant in range(4):
        g = make_grid(fill="0")
        for x in range(CELL):
            put(g, x, 0, "r")
            put(g, x, 8, "r")
        for y in range(0, 8):
            put(g, 0, y, "r")
        for y in range(8, 16):
            put(g, 8, y, "r")
        if variant == 1:
            put(g, 5, 5, "r")
            put(g, 12, 12, "o")
        elif variant == 2:
            put(g, 3, 11, "r")
        elif variant == 3:
            put(g, 13, 4, "r")
        blit(atlas, variant, 11, g)

    g = make_grid(fill="0")
    rect(g, 1, 1, 14, 14, "r")
    rect(g, 2, 2, 12, 2, "R")
    blit(atlas, 4, 11, g)

    g = make_grid(fill="0")
    rect(g, 0, 0, 16, 3, "R")
    rect(g, 0, 3, 16, 10, "r")
    rect(g, 0, 13, 16, 3, "0")
    blit(atlas, 5, 11, g)

    g = make_grid(fill="0")
    rect(g, 2, 1, 12, 14, "r")
    rect(g, 3, 2, 10, 4, "R")
    blit(atlas, 6, 11, g)

    for f in range(2):
        g = make_grid(fill="R")
        for y in range(1, 15, 4):
            ox = (f * 4 + y) % 6
            rect(g, ox, y, 4, 2, "o")
            put(g, (ox + 2) % 15, y, "g")
        blit(atlas, 7 + f, 11, g)


def draw_new_relics_and_skill(atlas):
    # Row 7 col 5..8: 신규 유물 4종, col 9: 스킬 아이콘
    colors = [("c", "B"), ("R", "o"), ("g", "o"), ("c", "W"), ("R", "g")]
    for i, (hi, lo) in enumerate(colors):
        g = make_grid()
        rect(g, 4, 3, 8, 10, "0")
        rect(g, 5, 4, 6, 8, lo)
        rect(g, 6, 5, 4, 5, hi)
        put(g, 7, 6, "W")
        blit(atlas, 5 + i, 7, g)


def draw_simple_mob(atlas, col_start, row, body, hi, eye):
    for c in range(8):
        g = make_grid()
        bob = 1 if (c % 2 == 1) else 0
        rect(g, 3, 4 + bob, 10, 9 - bob, "0")
        rect(g, 4, 5 + bob, 8, 7 - bob, body)
        rect(g, 5, 5 + bob, 6, 3, hi)
        if c < 4:  # 앞
            put(g, 5, 8 + bob, eye)
            put(g, 10, 8 + bob, eye)
        blit(atlas, col_start + c, row, g)


def draw_new_bosses(atlas):
    # Row 14~15: MireHydra (col 0..7, 32x32) & AbyssalLord (col 8..15, 32x32)
    specs = [(0, "e", "E", "g"), (8, "p", "R", "c")]
    for col_base, body, hi, eye in specs:
        for f in range(4):
            ox = (col_base + f * 2) * CELL
            oy = 14 * CELL
            g = make_grid(32, 32)
            bob = 1 if (f % 2 == 1) else 0
            rect(g, 6, 6 + bob, 20, 22 - bob, "0")
            rect(g, 7, 7 + bob, 18, 20 - bob, body)
            rect(g, 9, 8 + bob, 14, 6, hi)
            rect(g, 10, 14 + bob, 3, 3, eye)
            rect(g, 19, 14 + bob, 3, 3, eye)
            for y, row_px in enumerate(g):
                for x, ch in enumerate(row_px):
                    atlas.putpixel((ox + x, oy + y), PALETTE[ch])


def draw_shop(atlas):
    # Row 8: 상인 대기 2프레임(0..1), 금화 회전 2프레임(2..3), 진열대(4),
    #        상품 아이콘(5 회복 물약, 6 하트 조각, 7 수호 부적)
    # 큰 배낭(위 덮개와 금 버클)을 멘 보라 두건 상인. 게임이 좌우 반전해서도 그린다.
    merchant_idle = [
        "..000000000000..",
        ".0oooooooooooo0.",
        ".0nngnnnnnngnn0.",
        ".0n0000000000n0.",
        ".0n0pppppppr0n0.",
        ".0n0prrrrrrr0n0.",
        ".0n0ps0ss0sr0n0.",
        ".0n0psnnnnsr0n0.",
        "..00r0ssss0r00..",
        "..0rpnppppnpr0..",
        "..0snnnggnnns0..",
        "...0pppppppr0...",
        "...0rrrrrrrr0...",
        "....0nn00nn0....",
        ".....00..00.....",
        "................",
    ]
    # 숨쉬기: 발은 그대로 두고 윗몸을 1px 내린다(옷자락 밝은 줄을 접는다).
    merchant_breath = ["................"] + merchant_idle[0:11] + merchant_idle[12:]

    coin_face = [
        "................",
        "................",
        "................",
        "................",
        "......0000......",
        ".....0gggg0.....",
        "....0gWgggo0....",
        "....0gggggo0....",
        "....0gggggo0....",
        "....0ggggoo0....",
        ".....0oooo0.....",
        "......0000......",
        "................",
        "................",
        "................",
        "................",
    ]
    coin_edge = [
        "................",
        "................",
        "................",
        "................",
        ".......00.......",
        "......0Wo0......",
        "......0go0......",
        "......0go0......",
        "......0go0......",
        "......0go0......",
        "......0oo0......",
        ".......00.......",
        "................",
        "................",
        "................",
        "................",
    ]

    # 유물 받침대(14,0)와 같은 폭(다리 x 3..12, 천은 1px 늘어짐). 상품은 게임이 위에 띄워 그리므로 아래 9줄만 쓴다.
    stand = [
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "..000000000000..",
        "..0RRRRRRRRRR0..",
        "..0RRRRRRRRRR0..",
        "..0rrrrrrrrrr0..",
        "..0grgrgrgrgr0..",
        "...0onnnnnno0...",
        "...0n000000n0...",
        "...0n0....0n0...",
        "...000....000...",
        "................",
    ]

    # 상품 아이콘은 게임이 10x10 으로 줄여(최근접) 진열대 위에 띄운다. 줄일 때 1·3·6·9·14번 줄·열이
    # 빠지고 11·12번은 둘 중 하나만 남으므로, 윤곽·반짝임·십자 같은 핵심 픽셀은 남는 줄에 둔다.
    potion = [
        "................",
        "................",
        ".....00000......",
        ".....0non0......",
        ".....0non0......",
        "....0000000.....",
        ".....0www0......",
        "....00www00.....",
        "...0Wwwwwww0....",
        "..0wRRRRRRRw0...",
        "..0RRRRRRRRr0...",
        "..0RRRRRRRRr0...",
        "...0rRRRRrr0....",
        "....0000000.....",
        "................",
        "................",
    ]

    heart_piece = [
        "................",
        "................",
        "...0000.0000....",
        "..0RRRR0RRRR0...",
        "..0RRRRRRRRr0...",
        "..0RRRRWRRRr0...",
        "..0RRRRWRRRr0...",
        "..0RRWWWWWRr0...",
        "...0RRRWRRr0....",
        "....0RRWRr0.....",
        ".....0RRr0......",
        "......0r0.......",
        ".......0........",
        "................",
        "................",
        "................",
    ]

    guard_charm = [
        "................",
        ".......00.......",
        "......0gg0......",
        ".....0g..g0.....",
        "..000000000000..",
        "..0bBBBBBBBBb0..",
        "..0bBWBBBBBBb0..",
        "..0bBBBWcBBBb0..",
        "..0bBBBccBBBb0..",
        "...0bBBBBBBb0...",
        "....0bBBBBb0....",
        ".....0bBBb0.....",
        "......0bb0......",
        ".......00.......",
        "................",
        "................",
    ]

    sprites = [merchant_idle, merchant_breath, coin_face, coin_edge, stand, potion, heart_piece, guard_charm]
    for col, lines in enumerate(sprites):
        assert len(lines) == CELL and all(len(row) == CELL for row in lines), f"shop sprite {col} size"
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, col, 8, g)


def draw_upgrades(atlas):
    # Row 8 col 8..10: 체급 강화(Data/upgrades.json atlasCol) 아이콘. 같은 돌판 테두리 안에 문양만 바꿔 한 종류로 읽히게 한다.
    # 게임은 이 칸을 10x10 으로만 그린다. 16->10 최근접 축소에서 남는 줄·열은 0·2·4·5·7·8·10·12·13·15 이므로
    # 테두리는 0·15, 빛·그림자 면은 2·13 에 두고, 문양은 6x6 으로 그려 4·5·7·8·10·12 에 놓은 뒤 빠지는 줄·열은 이웃을 복사한다
    kept = [4, 5, 7, 8, 10, 12]
    glyph_index = {3: None, 4: 0, 5: 1, 6: 1, 7: 2, 8: 3, 9: 3, 10: 4, 11: 4, 12: 5}
    glyphs = {
        8: [  # Might: 위를 향한 검
            "..WW..",
            "..Wo..",
            "..Wo..",
            ".gggg.",
            "..nn..",
            "..gg..",
        ],
        9: [  # Vitality: 십자가 박힌 하트
            "RR..RR",
            "RRWWRr",
            "RWWWWr",
            "RRWWRr",
            ".RRRr.",
            "..Rr..",
        ],
        10: [  # Stalwart: 위 화살표가 새겨진 방패
            "BBBBBB",
            "BcWWBb",
            "BWBBWb",
            "BBBBBb",
            ".BBBb.",
            "..bb..",
        ],
    }
    assert len(kept) == 6
    for col, glyph in glyphs.items():
        assert len(glyph) == 6 and all(len(row) == 6 for row in glyph), f"upgrade glyph {col} size"
        g = make_grid()
        for y in range(CELL):
            for x in range(CELL):
                edge_y = y in (0, 15)
                edge_x = x in (0, 15)
                if edge_y and edge_x:
                    continue  # 둥근 모서리
                if edge_y or edge_x:
                    ch = "0"
                elif (x, y) in ((2, 2), (13, 2), (2, 13), (13, 13)):
                    ch = "g"
                elif y in (1, 2) or x in (1, 2):
                    ch = "5"
                elif y in (13, 14) or x in (13, 14):
                    ch = "3"
                else:
                    ch = "1"
                    gy = glyph_index.get(y)
                    gx = glyph_index.get(x)
                    if gy is not None and gx is not None and glyph[gy][gx] != ".":
                        ch = glyph[gy][gx]
                put(g, x, y, ch)
        blit(atlas, col, 8, g)


def draw_drops(atlas):
    # Row 8 col 11: 파란 하트(방어막). HUD·바닥 하트(7행 0칸)와 같은 모양을 파랑으로 다시 칠한다
    recolor = {PALETTE["R"]: PALETTE["B"]}
    for y in range(CELL):
        for x in range(CELL):
            px = atlas.getpixel((x, 7 * CELL + y))
            atlas.putpixel((11 * CELL + x, 8 * CELL + y), recolor.get(px, px))

    # Row 8 col 12..13: 강화 구슬(공격력·이동 속도). 바닥에서는 1배로, HUD 에서는 10x10 으로 그린다.
    # H 반짝임, M 몸, S 그림자, C 빛나는 속
    orb = [
        "................",
        "................",
        "................",
        "......0000......",
        ".....0HMMM0.....",
        "....0HMMMMS0....",
        "....0MMCCMS0....",
        "....0MCCCCS0....",
        "....0MMCCMS0....",
        "....0SMMMSS0....",
        ".....0SSSS0.....",
        "......0000......",
        "................",
        "................",
        "................",
        "................",
    ]
    assert len(orb) == CELL and all(len(row) == CELL for row in orb), "orb size"
    for col, colors in ((12, {"H": "W", "M": "R", "S": "r", "C": "o"}), (13, {"H": "W", "M": "E", "S": "e", "C": "c"})):
        g = make_grid()
        stamp_lines(g, 0, 0, ["".join(colors.get(ch, ch) for ch in row) for row in orb])
        blit(atlas, col, 8, g)


def draw_breakables(atlas):
    # Row 9: 부서지는 타일. 바닥 칸 위에 겹쳐 그리므로 바탕은 투명이다. 0 항아리('u'), 1 해골 더미('%')
    pot = [
        "................",
        "................",
        ".....000000.....",
        "....0oooooo0....",
        "....0n0000n0....",
        ".....0nnnn0.....",
        "....0nonnnn0....",
        "...0nogonnnn0...",
        "...0noonnnnn0...",
        "...0noonnnnn0...",
        "...0nonnnnnn0...",
        "....0nnnnnn0....",
        "....00nnnn00....",
        "...0000000000...",
        "................",
        "................",
    ]
    bones = [
        "................",
        "................",
        "................",
        "......00000.....",
        ".....0wWWww0....",
        ".....0wwwww0....",
        ".....0w0w0w0....",
        "..00.0wwwww0.00.",
        ".0Ww0.0w0w0.0wW0",
        ".0ww000000000ww0",
        "..00wwWwwWwww00.",
        ".0Ww0w0ww0w0wW0.",
        ".0ww00wwwww00ww0",
        "..000000000000..",
        "................",
        "................",
    ]
    for col, sprite in ((0, pot), (1, bones)):
        assert len(sprite) == CELL and all(len(row) == CELL for row in sprite), "breakable size"
        g = make_grid()
        stamp_lines(g, 0, 0, sprite)
        blit(atlas, col, 9, g)


def draw_shop_extras(atlas):
    # Row 8 col 14: 상점 물건 날쌘 깃털(구르기 쿨타임). 진열대 위에 1배로 그린다. c 깃, B 깃 그림자, W 깃대, n 깃촉
    feather = [
        "................",
        "............00..",
        "..........00cc0.",
        ".........0cccW0.",
        "........0cccWB0.",
        ".......0cccWcB0.",
        "......0cccWcB0..",
        ".....0cccWc00...",
        "....0cccWccB0...",
        "....0ccWccB0....",
        "...0ccWcB00.....",
        "...0cWcB0.......",
        "...0Wc00........",
        "..0n0...........",
        ".0n0............",
        "................",
    ]
    assert len(feather) == CELL and all(len(row) == CELL for row in feather), "feather size"
    g = make_grid()
    stamp_lines(g, 0, 0, feather)
    blit(atlas, 14, 8, g)


def draw_meta_icons(atlas):
    # Row 9 col 2: 영혼 조각(메타 성장 화폐). 금화와 같은 자리(칸 가운데 8x9)에 그려 HUD 의 동전 자리에 그대로 놓는다
    shard = [
        "................",
        "................",
        "................",
        ".......00.......",
        "......0Wp0......",
        ".....0Wppp0.....",
        "....0Wpppp10....",
        "....0pWppp10....",
        "....0ppWpp10....",
        ".....0ppp10.....",
        "......0p10......",
        ".......00.......",
        "................",
        "................",
        "................",
        "................",
    ]
    assert len(shard) == CELL and all(len(row) == CELL for row in shard), "shard size"
    g = make_grid()
    stamp_lines(g, 0, 0, shard)
    blit(atlas, 2, 9, g)


def draw_weapon_icons(atlas):
    # Row 9 col 3..5, 7..8: 무기 아이콘(검·창·활, 대검·버클러). 받침대·제단 위에 10x10 으로 줄여 그리므로 선을 두 칸 굵기로 둔다
    icons = [
        # 3: Sword
        [
            "................",
            "............000.",
            "...........0ww0.",
            "..........0w5w0.",
            ".........0w5w0..",
            "........0w5w0...",
            ".......0w5w0....",
            "......0w5w0.....",
            "..00.0w5w0......",
            "..0B0w5w0.......",
            "...0BB50........",
            "...0nBB0........",
            "..0n00BB0.......",
            ".0n0..000.......",
            ".00.............",
            "................",
        ],
        # 4: Spear
        [
            "................",
            "...........0000.",
            "..........0WWw0.",
            ".........0WWw0..",
            "........0wWw00..",
            "........0Rw0....",
            ".......0nR0.....",
            "......0nn0......",
            ".....0nn0.......",
            "....0nn0........",
            "...0nn0.........",
            "..0nn0..........",
            ".0nn0...........",
            ".0n0............",
            ".00.............",
            "................",
        ],
        # 5: Bow (시위는 줄여도 남는 5열에 둔다)
        [
            "................",
            "...000..........",
            "...0nn00........",
            "....0wno0.......",
            "....0w0no0......",
            "....0w.0no0.....",
            "....0w..0no0....",
            "....0w..0no0....",
            "....0w..0no0....",
            "....0w..0no0....",
            "....0w.0no0.....",
            "....0w0no0......",
            "....0wno0.......",
            "...0nn00........",
            "...000..........",
            "................",
        ],
    ]
    extra = [
        # 7: Greatsword (넓은 날과 긴 자루)
        [
            "..........00000.",
            ".........0WWww0.",
            "........0WWw5w0.",
            ".......0WWw5w00.",
            "......0WWw5w0...",
            ".....0WWw5w0....",
            "....0WWw5w0.....",
            "...0WWw5w0......",
            ".000Ww5w0.......",
            "0gg0w5w0........",
            "00gg050.........",
            "..0ngg0.........",
            ".0nn00g0........",
            "0nn0..00........",
            "0n0.............",
            "000.............",
        ],
        # 8: Buckler (둥근 방패 앞에 짧은 칼)
        [
            "................",
            "...........000..",
            "..........0Ww0..",
            ".....0000Ww50...",
            "...00bBB0w50....",
            "..0bBBB0w500....",
            "..0bBg0w50B0....",
            ".0bBgg0500BB0...",
            ".0bBg0n00gBB0...",
            ".0bB0n0ggBBB0...",
            ".0bBBgggBBBb0...",
            "..0bBBgBBBb0....",
            "..0bbBBBBbb0....",
            "...00bbbb00.....",
            ".....0000.......",
            "................",
        ],
    ]
    for i, lines in enumerate(icons):
        assert len(lines) == CELL and all(len(row) == CELL for row in lines), ("weapon icon size", i)
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, 3 + i, 9, g)
    for i, lines in enumerate(extra):
        assert len(lines) == CELL and all(len(row) == CELL for row in lines), ("weapon icon size", 7 + i)
        g = make_grid()
        stamp_lines(g, 0, 0, lines)
        blit(atlas, 7 + i, 9, g)


def draw_skill_icons(atlas):
    # Row 9 col 9..11: 스킬 아이콘(회전 베기·돌진 베기·불꽃 파도). skills.json atlasCol 이 이 칸을 가리킨다
    for i, icon in enumerate(atlas_fx.skill_icons()):
        blit(atlas, 9 + i, 9, icon)


def draw_curse_altar(atlas):
    # Row 9 col 6: 저주 제단. 피가 고인 윗면과 붉은 고리 문양을 새긴 돌 제단이다. 바닥 칸 위에 겹쳐 그린다
    altar = [
        "................",
        "................",
        "................",
        "................",
        ".00000000000000.",
        ".0RRRRRRRRRRRR0.",
        ".0rRrrRrrrRrRr0.",
        ".00000000000000.",
        "..034444444430..",
        "..0344rRRr4430..",
        "..034rR44Rr430..",
        "..0344rRRr4430..",
        "..033333333330..",
        "..022222222220..",
        ".00000000000000.",
        "................",
    ]
    assert len(altar) == CELL and all(len(row) == CELL for row in altar), "curse altar size"
    g = make_grid()
    stamp_lines(g, 0, 0, altar)
    blit(atlas, 6, 9, g)


def main():
    atlas = Image.new("RGBA", (WIDTH, HEIGHT), (0, 0, 0, 0))
    draw_floor_tiles(atlas)
    draw_player(atlas)
    draw_slime(atlas)
    draw_archer(atlas)
    draw_knight(atlas)
    draw_boss(atlas)
    draw_items_and_hud(atlas)
    draw_floor2_and_3_tiles(atlas)
    draw_new_relics_and_skill(atlas)
    draw_simple_mob(atlas, 0, 12, "e", "E", "o")
    draw_simple_mob(atlas, 8, 12, "p", "c", "W")
    draw_simple_mob(atlas, 0, 13, "r", "R", "g")
    draw_simple_mob(atlas, 8, 13, "3", "p", "R")
    draw_new_bosses(atlas)
    draw_shop(atlas)
    draw_upgrades(atlas)
    draw_drops(atlas)
    draw_breakables(atlas)
    draw_shop_extras(atlas)
    draw_meta_icons(atlas)
    draw_weapon_icons(atlas)
    draw_curse_altar(atlas)
    draw_skill_icons(atlas)

    root = Path(__file__).resolve().parent.parent / "Game" / "TopView"
    # 연출 스프라이트는 셀 영역(왼쪽 위 256x256) 오른쪽과 아래의 빈자리에 채운다
    fx_count = atlas_fx.build(atlas, PALETTE, [(256, 0, 256, 256), (0, 256, 512, 256)], root / "AtlasFx.h")

    out_path = root / "Assets" / "atlas.png"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    atlas.save(out_path)

    # 팔레트 검증: 투명 제외 20색 이내인지 확인
    colors = {px for px in atlas.getdata() if px[3] != 0}
    allowed = {v for k, v in PALETTE.items() if k != "."}
    extra = colors - allowed
    assert not extra, f"허용되지 않은 색상 발견: {extra}"
    assert len(colors) <= 20, f"색상 수 초과: {len(colors)}"
    print(f"Generated {out_path} ({WIDTH}x{HEIGHT}), unique opaque colors: {len(colors)}/20, fx sprites: {fx_count}")


if __name__ == "__main__":
    main()
