#!/usr/bin/env python3
"""Aseprite 원본 폴더를 스프라이트 시트(PNG + JSON)나 그림 한 장(PNG)으로 내보낸다.

원본 폴더 바로 아래의 *.aseprite·*.ase 를 파일 이름 순서로 하나씩, 같은 이름의 시트 PNG 와 JSON 으로 출력 폴더에 쓴다.
내보내기 설정은 framework::ParseAsepriteSheet 가 읽는 표준 설정이다(Docs/sprite_animation.md): 해시 형식, 태그·슬라이스·레이어 목록,
트림, 림 라이트용 여백. 시트 JSON 의 meta.image 는 출력 폴더 기준 파일 이름이다.
--image 를 주면 시트·JSON 대신 첫 프레임의 보이는 레이어를 합친 PNG 한 장을 캔버스 크기 그대로(트림·여백 없이) 쓴다.
원경처럼 통으로 그리는 그림용이다.

Aseprite 실행 파일은 --aseprite, 환경 변수 ASEPRITE, PATH 의 aseprite, 흔한 설치 경로(Steam·Program Files) 순서로 찾는다.

사용: python Tools/export_aseprite.py <원본 폴더> <출력 폴더> [--image] [--aseprite 실행 파일]
예:   python Tools/export_aseprite.py Game/SideView/Sprites Game/SideView/Assets
      python Tools/export_aseprite.py Game/LoomZero/Backdrops Game/LoomZero/Assets --image
"""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

EXPORT_FLAGS = [
    "--format", "json-hash",
    "--list-tags",
    "--list-slices",
    # 셀 사용자 데이터(프레임 이벤트)를 meta.layers[].cels 로 내보낸다
    "--list-layers",
    "--sheet-pack",
    "--trim",
    # 표준 스프라이트 셰이더의 림 라이트가 텍셀마다 두 칸 안의 이웃을 읽으므로 둘레를 비운다
    "--border-padding", "2",
    "--shape-padding", "4",
]

# 그림 한 장 모드. 숨긴 레이어는 빠지고, 프레임을 하나로 묶어야 출력 파일 이름에 프레임 번호가 붙지 않는다
IMAGE_FLAGS = ["--frame-range", "0,0"]

COMMON_PATHS = [
    r"C:\Program Files (x86)\Steam\steamapps\common\Aseprite\Aseprite.exe",
    r"C:\Program Files\Steam\steamapps\common\Aseprite\Aseprite.exe",
    r"C:\Program Files\Aseprite\Aseprite.exe",
    "/Applications/Aseprite.app/Contents/MacOS/aseprite",
    os.path.expanduser("~/.steam/steam/steamapps/common/Aseprite/aseprite"),
]


def find_aseprite(explicit):
    candidates = [explicit, os.environ.get("ASEPRITE"), shutil.which("aseprite")] + COMMON_PATHS
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return Path(candidate)
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path, help="Aseprite 원본 폴더")
    parser.add_argument("output", type=Path, help="시트 PNG·JSON 을 쓸 폴더")
    parser.add_argument("--image", action="store_true", help="시트·JSON 대신 첫 프레임을 합친 PNG 한 장을 캔버스 크기 그대로 쓴다")
    parser.add_argument("--aseprite", help="Aseprite 실행 파일")
    args = parser.parse_args()

    aseprite = find_aseprite(args.aseprite)
    if aseprite is None:
        print("Aseprite 실행 파일을 찾지 못했다. --aseprite 나 환경 변수 ASEPRITE 로 알려 준다", file=sys.stderr)
        return 1
    source = args.source.resolve()
    output = args.output.resolve()
    files = sorted(p for p in source.iterdir() if p.is_file() and p.suffix.lower() in (".aseprite", ".ase"))
    if not files:
        print(f"Aseprite 파일이 없다: {source}", file=sys.stderr)
        return 1
    output.mkdir(parents=True, exist_ok=True)
    for path in files:
        # 출력 폴더에서 이름만으로 내보내야 meta.image 가 상대 경로(파일 이름)가 된다
        sheet = path.stem + ".png"
        data = path.stem + ".json"
        if args.image:
            # 옵션은 앞에서부터 적용되므로 프레임 범위가 --save-as 보다 앞에 와야 한다
            command = [str(aseprite), "-b", str(path)] + IMAGE_FLAGS + ["--save-as", sheet]
            written = [output / sheet]
        else:
            command = [str(aseprite), "-b", str(path), "--sheet", sheet, "--data", data] + EXPORT_FLAGS
            written = [output / sheet, output / data]
        result = subprocess.run(command, cwd=output, capture_output=True, text=True)
        if result.returncode != 0:
            print(f"{path.name}: 내보내기 실패({result.returncode})\n{result.stdout}{result.stderr}", file=sys.stderr)
            return 1
        print(f"{path.name} -> {', '.join(str(p) for p in written)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
