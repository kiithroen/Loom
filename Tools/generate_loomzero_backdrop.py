#!/usr/bin/env python3
"""LoomZero 임시 원경 그림 생성기.

야외 방 원경(Game/LoomZero/Backdrop.h 의 Backdrops 표) 레이어 그림을 Game/LoomZero/Assets/backdrop_*.png 로 만든다.
그림은 가로로 반복해 그리므로 능선은 그림 폭에 정수 번 도는 사인 합이고, 맨 아래 줄은 화면 아래끝까지 늘여 그리므로 불투명하다.
알파는 0 과 255 만 쓴다(255 미만의 불투명 알파는 발광 텍셀이다, Framework/SpriteGlow.h).

사용: python Tools/generate_loomzero_backdrop.py [--preview 미리보기.png]
"""

import argparse
import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ASSET_DIR = ROOT / "Game" / "LoomZero" / "Assets"

CLEAR = (0, 0, 0, 0)


def hash1(x, seed):
    h = (x * 374761393 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) & 0xFFFF


def ridge(width, base, waves):
    """열마다 아래끝에서 잰 능선 높이. waves 는 (진폭, 그림 폭에 도는 횟수, 위상) 목록이다"""
    heights = []
    for x in range(width):
        h = base
        for amp, cycles, phase in waves:
            h += amp * math.sin(2.0 * math.pi * cycles * x / width + phase)
        heights.append(int(round(h)))
    return heights


def fill_ridge(img, heights, body, edge, cap=None, cap_above=0):
    """능선 아래를 body 로 칠하고 맨 위 한 픽셀은 edge, 능선이 cap_above 보다 높은 열의 꼭대기 몇 줄은 cap 으로 칠한다"""
    w, h = img.size
    px = img.load()
    for x in range(w):
        top = h - heights[x]
        for y in range(max(0, top), h):
            px[x, y] = body
        if 0 <= top < h:
            px[x, top] = edge
        if cap and heights[x] > cap_above:
            depth = (heights[x] - cap_above) // 2 + 1
            for y in range(max(0, top), min(h, top + depth)):
                px[x, y] = cap


def far_mountains():
    w, h = 320, 96
    img = Image.new("RGBA", (w, h), CLEAR)
    heights = ridge(w, 44, [(16, 2, 0.4), (9, 5, 1.3), (4, 11, 2.2)])
    fill_ridge(img, heights, (92, 104, 156, 255), (128, 140, 188, 255), (206, 214, 236, 255), 62)
    # 아래쪽은 옅은 띠로 멀어 보이게 한다
    px = img.load()
    for y in range(h - 14, h):
        for x in range(w):
            if px[x, y][3]:
                px[x, y] = (110, 124, 172, 255)
    return img


def mid_hills():
    w, h = 256, 72
    img = Image.new("RGBA", (w, h), CLEAR)
    heights = ridge(w, 36, [(10, 2, 0.0), (6, 3, 0.7), (3, 7, 1.9)])
    fill_ridge(img, heights, (60, 108, 112, 255), (96, 150, 134, 255))
    # 능선 위 덤불
    px = img.load()
    for x in range(w):
        if hash1(x // 6, 7) % 5 == 0:
            top = h - heights[x]
            bump = 2 + hash1(x // 6, 8) % 3
            for y in range(max(0, top - bump), top):
                px[x, y] = (72, 126, 120, 255)
    return img


def near_trees():
    w, h = 192, 64
    img = Image.new("RGBA", (w, h), CLEAR)
    body = (34, 66, 60, 255)
    edge = (52, 96, 78, 255)
    heights = [18 + int(round(2 * math.sin(2.0 * math.pi * 3 * x / w))) for x in range(w)]
    fill_ridge(img, heights, body, edge)
    px = img.load()
    # 전나무. 줄기 가운데 cx 에서 아래로 갈수록 넓어지는 삼각형이고 그림 폭을 넘으면 반대쪽에 이어 그린다
    spacing = 16
    for i in range(w // spacing):
        cx = i * spacing + hash1(i, 3) % 10
        tree_h = 24 + hash1(i, 4) % 22
        base = h - heights[cx % w] + 2
        for dy in range(tree_h):
            y = base - tree_h + dy
            half = (dy * 9) // 20
            for dx in range(-half, half + 1):
                x = (cx + dx) % w
                if 0 <= y < h:
                    px[x, y] = edge if dx == -half or dy == 0 else body
    return img


LAYERS = {
    "backdrop_hills_far.png": far_mountains,
    "backdrop_hills_mid.png": mid_hills,
    "backdrop_hills_near.png": near_trees,
}


def write_preview(images, path, scale=3):
    """하늘 위에 레이어를 아래끝 맞춰 겹친 미리보기"""
    width = 320
    height = max(img.height for img in images) + 8
    preview = Image.new("RGBA", (width, height), (120, 150, 196, 255))
    for img in images:
        for x in range(0, width, img.width):
            preview.alpha_composite(img, (x, height - img.height))
    preview.resize((width * scale, height * scale), Image.NEAREST).save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--preview", help="확대한 미리보기 PNG 경로")
    args = parser.parse_args()
    ASSET_DIR.mkdir(parents=True, exist_ok=True)
    images = []
    for name, make in LAYERS.items():
        img = make()
        img.save(ASSET_DIR / name)
        images.append(img)
        print(f"{(ASSET_DIR / name).relative_to(ROOT)} ({img.width}x{img.height})")
    if args.preview:
        write_preview(images, args.preview)


if __name__ == "__main__":
    main()
