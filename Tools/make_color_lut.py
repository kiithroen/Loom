"""색 보정 LUT 의 항등 스트립 PNG 를 만든다(배치는 Framework/PostFx.h 의 ColorLut).

한 변이 N 칸이면 그림은 가로 N*N, 세로 N 이다. 왼쪽부터 N 칸 폭 조각 N 개가 B = 0 ~ 1 순서로 놓이고, 조각 안에서 가로가
R(왼쪽이 0), 세로가 G(위쪽이 0)다. 게임 화면 캡처 옆에 이 그림을 붙여 이미지 편집기에서 함께 색 보정한 뒤 LUT 부분만 잘라
게임 에셋으로 쓴다. 칸 값은 framework::GenColorLutIdentity 와 같다.
"""

import argparse
from pathlib import Path

from PIL import Image


def level(i, last):
    """칸 번호 i 의 8비트 값: i * 255 / last 를 반올림한다"""
    return (i * 510 + last) // (2 * last)


def main():
    parser = argparse.ArgumentParser(description="색 보정 LUT 의 항등 스트립 PNG 를 만든다")
    parser.add_argument("output", type=Path, help="출력 PNG 경로")
    parser.add_argument(
        "--size",
        type=int,
        default=16,
        help="한 변의 칸 수. 16 이면 항등 LUT 가 8비트 값을 그대로 돌려준다. 게임이 올리는 범위는 kColorLutMinSize ~ kColorLutMaxSize 다",
    )
    args = parser.parse_args()
    n = args.size
    if n < 2 or n > 32:
        parser.error("--size 는 2 ~ 32 사이여야 한다")
    last = n - 1
    image = Image.new("RGB", (n * n, n))
    pixels = image.load()
    for g in range(n):
        for b in range(n):
            for r in range(n):
                pixels[b * n + r, g] = (level(r, last), level(g, last), level(b, last))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    image.save(args.output)
    print(f"{args.output}: {n * n}x{n}")


if __name__ == "__main__":
    main()
