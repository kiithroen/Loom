#!/usr/bin/env python3
"""포즈 데이터(JSON)로 부위별 단색 마네킹을 그려 Aseprite 원본(.aseprite)을 쓴다.

디자인 없는 임시 캐릭터용이다. 부위마다 레이어를 나눠 쓰므로 진짜 그림은 이 파일을 열어 포즈 위에 덧그린다.
출력은 Tools/export_aseprite.py 가 읽는 표준 원본이다(Docs/sprite_animation.md): 태그, 프레임 길이, pivot 슬라이스(피벗 켬),
상자 슬라이스(태그 첫 프레임마다 키), 셀 사용자 데이터(프레임 이벤트).

공통 필드: canvas [너비, 높이], pivot [x, 바닥 y](캔버스 픽셀), colors 와 layers(아래에서 위로, 레이어마다 단색 하나),
tags [{name, base, frames: [{ms, events, ...}], boxes, box_min_x, box_layers}]. 캐릭터는 오른쪽을 본다.
태그의 base 에 앞서 적은 태그 이름을 적으면 프레임마다 그 태그의 같은 번호 프레임 필드(ms·events 포함)를 깔고 적은 필드로 덮어쓴다.
프레임 수가 같아야 한다. 다리·몸통은 그대로 두고 팔만 바꾼 변형(달리며 쏘기)처럼 원래 태그를 따라가야 하는 태그에 쓴다.
rig 필드가 리그 종류를 고른다. humanoid(기본)는 관절 각도로 사람 몸을, shapes 는 도형 목록으로 잡몹·보스 같은 몸을 그린다.

humanoid: 각도는 도(degree)이고 아래 방향이 0, 앞(오른쪽)이 90, 위가 180, 뒤가 270(-90)이다.
- lean: 가슴이 똑바로 선 데서 앞으로 기운 각도. 골반은 그 절반만 기운다
- near_leg·far_leg: [허벅지 각도, 무릎을 뒤로 접은 각도]. 정강이 각도 = 허벅지 - 무릎
- near_arm·far_arm: [위팔 각도, 팔꿈치를 앞으로 접은 각도]. 아래팔 각도 = 위팔 + 팔꿈치
- lift: 바닥에서 뜬 높이(px). 가장 낮은 몸 픽셀(칼날·궤적은 빼고)이 바닥 - lift 에 오게 세로로 맞춘다
- bob: 가슴 높이 변화(px), hip_dx·head_dx: 엉덩이·머리 가로 이동(px)
- saber: 칼날 각도. 칼은 saber_arm(기본 near) 손에 쥔다
- trail: 베기 궤적이 시작한 칼끝 각도. 칼을 쥔 어깨를 중심으로 지금 칼끝 각도까지 초승달 띠를 그린다(각도는 감싸지 않고 적은 그대로 잇는다).
  바깥 둘레는 칼끝이 지나는 원이고, 두께는 양 끝에서 body.trail_thin, 가운데에서 body.trail_thick 이다
- events: 셀 사용자 데이터로 넣을 프레임 이벤트 이름

- 이벤트는 가슴(torso) 셀에, 상자는 칼날·궤적(saber·trail) 픽셀로 잰다
- body.chest_parts: 레이어 -> 다각형 목록. 점은 chest_poly 와 같은 [앞 거리, 위 거리, 가슴 높이 배율]이고 가슴과 함께 기운다(등에 멘 장치처럼 몸에 붙은 부품)
- fx: 레이어 -> 도형 목록(전기 불꽃·잔상 같은 효과). 도형은 shapes 리그와 같은 꼴이고 좌표는 피벗 기준(x 앞, y 바닥에서 위)이라 몸을 세로로
  맞출 때 옮기지 않는다. {"at": 점 이름, "shapes": [...]} 로 묶으면 그 관절 기준 좌표(x 앞, y 위)가 되어 몸과 함께 옮겨진다.
  점 이름: head, neck, waist, hip, shoulder_near·far, hand_near·far, toe_near·far. 몸을 바닥에 맞출 때 fx 레이어 픽셀은 세지 않는다

shapes: 좌표는 피벗 기준 px 이고 x 는 앞(오른쪽), y 는 바닥에서 위로 잰 높이다. 세로로 맞추지 않고 적은 자리에 그린다.
- 도형: ["rect", x0, y0, x1, y1], ["ellipse", cx, cy, rx, ry](끝에 "top"·"bottom" 을 붙이면 그 절반만), ["disc", [x, y], r],
  ["cap", [x0, y0], [x1, y1], r0, r1](두 끝 반지름이 다른 캡슐, r1 을 빼면 r0), ["poly", [[x, y], ...]]
- parts: 이름 -> 도형 목록. 프레임에서는 도형 대신 부품 이름이나 {"part": 이름, "dx": .., "dy": ..} 를 적는다
- base: 레이어 -> 도형 목록. 프레임은 base 위에 shapes(레이어 -> 도형 목록)로 레이어를 통째로 갈음하고, "base": false 면 base 를 쓰지 않는다
- 프레임 offset: 레이어 -> [dx, dy] 로 그 레이어를 옮기고, dx·dy 는 프레임 전체를 옮긴다. pose: poses 의 이름을 적으면 그 프레임 필드를 깔고
  덮어쓴다(shapes·offset 은 레이어 단위로 덮는다)
- event_layer: 이벤트를 넣을 셀의 레이어(기본 맨 아래 레이어), box_layers: 상자를 잴 레이어 목록

상자 슬라이스는 태그의 boxes 에 이름을 적으면, 그 이름 이벤트가 있는 프레임들에서 상자 레이어 픽셀을 모두 덮는 사각형을 태그 첫 프레임 키로 넣는다.
태그의 box_min_x(피벗 기준 px, 기본 0)보다 뒤쪽 픽셀은 상자에서 뺀다. 머리 위로 넘기는 궤적이 몸 뒤까지 판정을 넓히지 않게 한다.
태그에 box_layers 를 적으면 그 태그의 상자는 리그의 box_layers 대신 그 레이어로 잰다. 한 상자를 태그마다 다른 부위(약점·주먹)에 둘 때 쓴다.

사용: python Tools/mannequin_sprite.py <포즈.json> <출력.aseprite> [--preview 폴더]
예:   python Tools/mannequin_sprite.py Game/LoomZero/Sprites/Player.poses.json Game/LoomZero/Sprites/Player.aseprite
"""

import argparse
import json
import math
import struct
import sys
import zlib
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # 미리보기에만 쓴다
    Image = None

SIDES = ("near", "far")


def rad(d):
    return math.radians(d)


def down_dir(angle):
    # 아래에서 앞으로 angle 만큼 돈 단위 벡터(화면 좌표, y 아래가 +)
    return math.sin(rad(angle)), math.cos(rad(angle))


def hex_rgb(text):
    text = text.lstrip("#")
    return tuple(int(text[i:i + 2], 16) for i in (0, 2, 4))


# ---- 모양 ----

def inside(shape, x, y):
    kind = shape[0]
    if kind == "poly":
        pts = shape[1]
        hit = False
        for i in range(len(pts)):
            (x1, y1), (x2, y2) = pts[i], pts[i - 1]
            if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
                hit = not hit
        return hit
    if kind == "disc":
        _, (cx, cy), r = shape
        return (x - cx) ** 2 + (y - cy) ** 2 <= r * r
    if kind == "rect":
        _, x0, y0, x1, y1 = shape
        return x0 <= x < x1 and y0 <= y < y1
    if kind == "ellipse":
        # half: 화면 위쪽 절반(-1)만, 아래쪽 절반(1)만, 전부(0)
        _, (cx, cy), rx, ry, half = shape
        if half and (y - cy) * half < 0:
            return False
        return ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1.0
    if kind == "band":
        # 중심 둘레의 초승달 띠. 바깥 둘레는 radius 이고, 두께는 양 끝(a0·a1)에서 thin, 가운데에서 thick 이다
        _, (cx, cy), radius, a0, a1, thin, thick = shape
        dx, dy = x - cx, y - cy
        dist = math.hypot(dx, dy)
        ang = math.degrees(math.atan2(dx, dy))
        lo, hi = min(a0, a1), max(a0, a1)
        # 적은 각도 범위로 옮겨 본다(감싸지 않고 360 씩 돌려 맞춘다)
        while ang < lo:
            ang += 360.0
        while ang > hi:
            ang -= 360.0
        if not lo <= ang <= hi:
            return False
        t = 0.0 if a1 == a0 else (ang - a0) / (a1 - a0)
        width = thin + (thick - thin) * math.sin(math.pi * t)
        return radius - width <= dist <= radius
    _, (ax, ay), (bx, by), ra, rb = shape  # 캡슐: 두 끝 반지름이 다를 수 있다
    dx, dy = bx - ax, by - ay
    length2 = dx * dx + dy * dy
    t = 0.0 if length2 == 0 else max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / length2))
    qx, qy = ax + t * dx, ay + t * dy
    r = ra + (rb - ra) * t
    return (x - qx) ** 2 + (y - qy) ** 2 <= r * r


def raster(shape, width, height):
    mask = {(x, y) for y in range(height) for x in range(width) if inside(shape, x + 0.5, y + 0.5)}
    # 원을 픽셀 가운데로 찍으면 상하좌우 끝에 1px 혹이 생긴다. 같은 모양 안 이웃이 하나 이하인 픽셀은 버린다.
    # 칼날·궤적처럼 1px 굵기로 그리는 모양은 대각선 픽셀이 통째로 지워지므로 거르지 않는다
    if shape[0] in ("band", "rect") or (shape[0] == "cap" and min(shape[3], shape[4]) < 1.4) \
            or (shape[0] == "ellipse" and min(shape[2], shape[3]) < 1.4):
        return mask
    return {(x, y) for (x, y) in mask
            if ((x - 1, y) in mask) + ((x + 1, y) in mask) + ((x, y - 1) in mask) + ((x, y + 1) in mask) >= 2}


# ---- 포즈 ----

def canvas_shape(entry, pt):
    """shapes 리그 꼴 도형 하나를 캔버스 도형으로 바꾼다. pt(x, y) 는 도형 좌표(y 위가 +)를 캔버스 좌표로 옮긴다"""
    kind = entry[0]
    if kind == "rect":
        _, x0, y0, x1, y1 = entry
        (ax, ay), (bx, by) = pt(x0, y0), pt(x1, y1)
        return ("rect", min(ax, bx), min(ay, by), max(ax, bx), max(ay, by))
    if kind == "ellipse":
        half = {"top": -1, "bottom": 1}.get(entry[5] if len(entry) > 5 else "", 0)
        return ("ellipse", pt(entry[1], entry[2]), entry[3], entry[4], half)
    if kind == "disc":
        return ("disc", pt(*entry[1]), entry[2])
    if kind == "cap":
        r0 = entry[3]
        return ("cap", pt(*entry[1]), pt(*entry[2]), r0, entry[4] if len(entry) > 4 else r0)
    if kind == "poly":
        return ("poly", [pt(*q) for q in entry[1]])
    raise SystemExit(f"모르는 도형: {kind}")


class Rig:
    event_layer = "torso"
    box_layers = ("saber", "trail")

    def __init__(self, spec):
        self.w, self.h = spec["canvas"]
        self.pivot_x, self.ground = spec["pivot"]
        self.b = spec["body"]
        self.colors = {name: hex_rgb(c) for name, c in spec["colors"].items()}
        self.layers = spec["layers"]  # 아래에서 위로

    def leg_points(self, hip, thigh, knee):
        b = self.b
        tx, ty = down_dir(thigh)
        k = (hip[0] + tx * b["thigh"], hip[1] + ty * b["thigh"])
        sx, sy = down_dir(thigh - knee)
        ankle = (k[0] + sx * b["shin"], k[1] + sy * b["shin"])
        # 발은 정강이에 직각으로 앞을 향한다
        fx, fy = down_dir(thigh - knee - 90)
        toe = (ankle[0] - fx * b["foot"], ankle[1] - fy * b["foot"])
        return k, ankle, toe

    def pose(self, p):
        """프레임 하나를 레이어 이름 -> 픽셀 집합으로 그린다. 상자 계산용으로 칼날·궤적 픽셀도 레이어에 든다"""
        b = self.b
        lean = p.get("lean", 0)
        # 엉덩이를 원점에 두고 다리 끝을 구해, 가장 낮은 점이 바닥에 닿게 엉덩이 높이를 정한다(마지막에 픽셀로 다시 맞춘다)
        lowest = 0.0
        for side in SIDES:
            _, ankle, toe = self.leg_points((0.0, 0.0), *p[f"{side}_leg"])
            lowest = max(lowest, ankle[1] + b["r_shin"], toe[1] + b["r_shin"])
        hip = (self.pivot_x + p.get("hip_dx", 0), self.ground - lowest)

        def axes(angle):
            return (math.sin(rad(angle)), -math.cos(rad(angle))), (math.cos(rad(angle)), math.sin(rad(angle)))

        def at(origin, axis, w, d):
            (ux, uy), (fx, fy) = axis
            return (origin[0] + ux * d + fx * w, origin[1] + uy * d + fy * w)

        pelvis_ax = axes(lean * 0.5)
        chest_ax = axes(lean)
        waist = at(hip, pelvis_ax, 0, b["pelvis_up"])
        chest_h = b["chest_h"] + p.get("bob", 0)
        neck_base = at(waist, chest_ax, 0, chest_h)
        # 3/4 몸통: 가까운 어깨·엉덩이는 몸 뒤쪽(-), 먼 쪽은 앞쪽(+)으로 벌어진다
        shoulders = {s: at(waist, chest_ax, sign * b["shoulder_w"], chest_h - b["shoulder_drop"])
                     for s, sign in (("near", -1), ("far", 1))}
        hips = {s: at(hip, pelvis_ax, sign * b["hip_w"], 0) for s, sign in (("near", -1), ("far", 1))}
        head_c = at(neck_base, chest_ax, p.get("head_dx", b["head_dx"]), b["head_r"] - b["head_sink"])

        shapes = {name: [] for name in self.layers}
        hands = {}
        toes = {}
        for side in SIDES:
            shoulder_angle, elbow = p[f"{side}_arm"]
            sh = shoulders[side]
            ex, ey = down_dir(shoulder_angle)
            e = (sh[0] + ex * b["upper_arm"], sh[1] + ey * b["upper_arm"])
            fx, fy = down_dir(shoulder_angle + elbow)
            hand = (e[0] + fx * b["fore_arm"], e[1] + fy * b["fore_arm"])
            hands[side] = hand
            shapes[f"arm_{side}"] += [("cap", sh, e, b["r_arm"], b["r_arm"]),
                                      ("cap", e, hand, b["r_arm"], b["r_arm"] + 0.3)]
            k, ankle, toe = self.leg_points(hips[side], *p[f"{side}_leg"])
            toes[side] = toe
            shapes[f"leg_{side}"] += [("cap", hips[side], k, b["r_leg"], b["r_shin"] + 0.2),
                                      ("cap", k, ankle, b["r_shin"], b["r_shin"]),
                                      ("cap", ankle, toe, b["r_shin"] - 0.3, 1.1)]
        top = chest_h
        shapes["pelvis"].append(("poly", [at(hip, pelvis_ax, w, d) for w, d in b["pelvis_poly"]]))
        shapes["torso"].append(("poly", [at(waist, chest_ax, w, d + t * top) for w, d, t in b["chest_poly"]]))
        shapes["head"].append(("disc", head_c, b["head_r"]))
        for layer, polys in b.get("chest_parts", {}).items():
            for poly in polys:
                shapes[layer].append(("poly", [at(waist, chest_ax, w, d + t * top) for w, d, t in poly]))
        points = {"head": head_c, "neck": neck_base, "waist": waist, "hip": hip}
        for side in SIDES:
            points[f"shoulder_{side}"] = shoulders[side]
            points[f"hand_{side}"] = hands[side]
            points[f"toe_{side}"] = toes[side]

        if "saber" in p:
            side = p.get("saber_arm", "near")
            hand = hands[side]
            dx, dy = down_dir(p["saber"])
            tip = (hand[0] + dx * b["blade"], hand[1] + dy * b["blade"])
            shapes["saber"].append(("cap", hand, tip, b["r_blade"], b["r_blade"]))
            if "trail" in p:
                sh = shoulders[side]
                radius = math.hypot(tip[0] - sh[0], tip[1] - sh[1]) + 0.5
                now = math.degrees(math.atan2(tip[0] - sh[0], tip[1] - sh[1]))
                start = p["trail"]
                # 지금 칼끝 각도를 시작 각도 쪽 같은 바퀴로 옮긴다
                while now - start > 180:
                    now -= 360
                while start - now > 180:
                    now += 360
                shapes["trail"].append(("band", sh, radius, start, now, b["trail_thin"], b["trail_thick"]))

        pixels = {}
        for name in self.layers:
            got = set()
            for shape in shapes[name]:
                got |= raster(shape, self.w, self.h)
            pixels[name] = got
        # 바닥에는 몸만 맞춘다. 발보다 낮게 내린 칼날·궤적은 몸을 들어 올리지 않고 캔버스 밖으로 잘린다
        body = set().union(*(got for name, got in pixels.items() if name not in self.box_layers))
        bottom = max(y for _, y in body) + 1
        dy = (self.ground - p.get("lift", 0)) - bottom
        if dy:
            pixels = {name: {(x, y + dy) for (x, y) in got if 0 <= y + dy < self.h} for name, got in pixels.items()}
        # 효과는 몸을 바닥에 맞춘 뒤에 그린다. 피벗 기준 도형은 그대로, 관절 기준 도형은 몸과 같이 dy 만큼 옮긴 자리에 둔다
        for layer, entries in p.get("fx", {}).items():
            for entry in entries:
                if isinstance(entry, dict):
                    ax, ay = points[entry["at"]]
                    pt = (lambda ax, ay: lambda x, y: (ax + x, ay + dy - y))(ax, ay)
                    group = entry["shapes"]
                else:
                    pt = lambda x, y: (self.pivot_x + x, self.ground - y)
                    group = [entry]
                for shape in group:
                    pixels[layer] |= raster(canvas_shape(shape, pt), self.w, self.h)
        return pixels


class ShapeRig:
    """도형 목록으로 프레임을 그린다. 좌표는 피벗 기준이고 y 는 바닥에서 위로 잰 높이다"""

    def __init__(self, spec):
        self.w, self.h = spec["canvas"]
        self.pivot_x, self.ground = spec["pivot"]
        self.colors = {name: hex_rgb(c) for name, c in spec["colors"].items()}
        self.layers = spec["layers"]  # 아래에서 위로
        self.parts = spec.get("parts", {})
        self.base = spec.get("base", {})
        self.poses = spec.get("poses", {})
        self.event_layer = spec.get("event_layer", self.layers[0])
        self.box_layers = tuple(spec.get("box_layers", ()))

    def frame_spec(self, p):
        if "pose" not in p:
            return p
        merged = dict(self.frame_spec(self.poses[p["pose"]]))
        for k, v in p.items():
            if k in ("shapes", "offset"):
                # 레이어 표는 레이어 단위로 덮는다
                merged[k] = {**merged.get(k, {}), **v}
            elif k != "pose":
                merged[k] = v
        return merged

    def canvas_shape(self, entry, dx, dy):
        return canvas_shape(entry, lambda x, y: (self.pivot_x + x + dx, self.ground - (y + dy)))

    def expand(self, entries, dx, dy):
        # 부품 이름과 {"part": ..} 를 풀어 캔버스 도형 목록으로 바꾼다
        out = []
        for e in entries:
            if isinstance(e, str):
                e = {"part": e}
            if isinstance(e, dict):
                out += self.expand(self.parts[e["part"]], dx + e.get("dx", 0), dy + e.get("dy", 0))
            else:
                out.append(self.canvas_shape(e, dx, dy))
        return out

    def pose(self, p):
        p = self.frame_spec(p)
        layers = dict(self.base) if p.get("base", True) else {}
        layers.update(p.get("shapes", {}))
        offsets = p.get("offset", {})
        pixels = {}
        for name in self.layers:
            ox, oy = offsets.get(name, (0, 0))
            got = set()
            for shape in self.expand(layers.get(name, []), p.get("dx", 0) + ox, p.get("dy", 0) + oy):
                got |= raster(shape, self.w, self.h)
            pixels[name] = got
        return pixels


# ---- Aseprite 쓰기 ----

def s_string(text):
    raw = text.encode("utf-8")
    return struct.pack("<H", len(raw)) + raw


def chunk(kind, data):
    return struct.pack("<IH", len(data) + 6, kind) + data


def layer_chunk(name):
    # 보임·편집 가능, 일반 레이어, 불투명
    return chunk(0x2004, struct.pack("<HHHHHHB3x", 3, 0, 0, 0, 0, 0, 255) + s_string(name))


def cel_chunk(index, x, y, w, h, rgba):
    head = struct.pack("<HhhBHh5x", index, x, y, 255, 2, 0)
    return chunk(0x2005, head + struct.pack("<HH", w, h) + zlib.compress(rgba))


def user_data_chunk(text):
    return chunk(0x2020, struct.pack("<I", 1) + s_string(text))


def tags_chunk(tags):
    data = struct.pack("<H8x", len(tags))
    for name, start, end in tags:
        data += struct.pack("<HHBH6x3Bx", start, end, 0, 0, 0, 0, 0) + s_string(name)
    return chunk(0x2018, data)


def slice_chunk(name, keys, pivot=None):
    flags = 2 if pivot is not None else 0
    data = struct.pack("<III", len(keys), flags, 0) + s_string(name)
    for frame, (x, y, w, h) in keys:
        data += struct.pack("<IiiII", frame, x, y, w, h)
        if pivot is not None:
            data += struct.pack("<ii", *pivot)
    return chunk(0x2022, data)


def palette_chunk(named):
    data = struct.pack("<III8x", len(named), 0, len(named) - 1)
    for name, (r, g, b) in named:
        data += struct.pack("<HBBBB", 1, r, g, b, 255) + s_string(name)
    return chunk(0x2019, data)


def color_profile_chunk():
    return chunk(0x2007, struct.pack("<HHI8x", 1, 0, 0))


def write_aseprite(path, rig, frames, tags, slices):
    """frames: [(길이 ms, {레이어: 픽셀 집합}, [이벤트])], tags: [(이름, 처음,끝)], slices: [(이름, [(프레임, 사각형)], 피벗)]"""
    event_layer = rig.layers.index(rig.event_layer)
    body = b""
    for fi, (ms, pixels, events) in enumerate(frames):
        chunks = []
        if fi == 0:
            chunks.append(color_profile_chunk())
            chunks.append(palette_chunk(list(rig.colors.items())))
            chunks += [layer_chunk(name) for name in rig.layers]
            chunks.append(tags_chunk(tags))
            chunks += [slice_chunk(name, keys, pivot) for name, keys, pivot in slices]
        for li, name in enumerate(rig.layers):
            got = pixels[name]
            if not got:
                continue
            x0 = min(x for x, _ in got)
            y0 = min(y for _, y in got)
            w = max(x for x, _ in got) - x0 + 1
            h = max(y for _, y in got) - y0 + 1
            r, g, b = rig.colors[name]
            buf = bytearray(w * h * 4)
            for (x, y) in got:
                o = ((y - y0) * w + (x - x0)) * 4
                buf[o:o + 4] = bytes((r, g, b, 255))
            chunks.append(cel_chunk(li, x0, y0, w, h, bytes(buf)))
            # 이벤트는 늘 그리는 셀(사람 몸은 가슴)의 사용자 데이터로 넣는다
            if li == event_layer and events:
                chunks.append(user_data_chunk(" ".join(events)))
        data = b"".join(chunks)
        body += struct.pack("<IHHH2xI", 16 + len(data), 0xF1FA, min(len(chunks), 0xFFFF), ms, len(chunks)) + data
    header = struct.pack("<IHHHHHIHIIB3xHBBhhHH84x", 128 + len(body), 0xA5E0, len(frames), rig.w, rig.h, 32, 1, 100,
                         0, 0, 0, len(rig.colors), 1, 1, 0, 0, 16, 16)
    Path(path).write_bytes(header + body)


# ---- 미리보기 ----

def composite(rig, pixels):
    img = Image.new("RGBA", (rig.w, rig.h), (0, 0, 0, 0))
    px = img.load()
    for name in rig.layers:
        col = rig.colors[name] + (255,)
        for (x, y) in pixels[name]:
            px[x, y] = col
    return img


def write_preview(folder, rig, frames, tags, scale=4):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    bg = (34, 32, 52, 255)
    widest = max(end - start + 1 for _, start, end in tags)
    sheet = Image.new("RGBA", (widest * rig.w * scale, len(tags) * rig.h * scale), bg)
    for row, (name, start, end) in enumerate(tags):
        imgs = [composite(rig, frames[i][1]) for i in range(start, end + 1)]
        for col, img in enumerate(imgs):
            sheet.alpha_composite(img.resize((rig.w * scale, rig.h * scale), Image.NEAREST),
                                  (col * rig.w * scale, row * rig.h * scale))
        gif = []
        for img in imgs:
            g = Image.new("RGBA", img.size, bg)
            g.alpha_composite(img)
            gif.append(g.resize((rig.w * scale, rig.h * scale), Image.NEAREST).convert("P", palette=Image.ADAPTIVE))
        gif[0].save(folder / f"{name}.gif", save_all=True, append_images=gif[1:],
                    duration=[frames[i][0] for i in range(start, end + 1)], loop=0)
    sheet.save(folder / "sheet.png")


# ---- 본문 ----

def build(spec):
    rigs = {"humanoid": Rig, "shapes": ShapeRig}
    rig = rigs[spec.get("rig", "humanoid")](spec)
    frames, tags, slices = [], [], []
    box_keys = {}
    written = {}  # 이미 펼친 태그 이름 -> 프레임 필드 목록(base 가 앞서 적은 태그만 가리키게 한다)
    for tag in spec["tags"]:
        start = len(frames)
        specs = tag["frames"]
        if "base" in tag:
            base = written.get(tag["base"])
            if base is None:
                raise SystemExit(f"{tag['name']}: base {tag['base']} 가 앞서 적은 태그가 아니다")
            if len(base) != len(specs):
                raise SystemExit(f"{tag['name']}: 프레임 수 {len(specs)} 가 base {tag['base']} 의 {len(base)} 와 다르다")
            specs = [{**b, **p} for b, p in zip(base, specs)]
        written[tag["name"]] = specs
        for p in specs:
            frames.append((int(p["ms"]), rig.pose(p), list(p.get("events", []))))
        end = len(frames) - 1
        tags.append((tag["name"], start, end))
        for box in tag.get("boxes", []):
            got = set()
            min_x = rig.pivot_x + tag.get("box_min_x", 0)
            layers = tuple(tag.get("box_layers", rig.box_layers))
            for i in range(start, end + 1):
                if box in frames[i][2]:
                    got |= {(x, y) for name in layers for (x, y) in frames[i][1][name] if x >= min_x}
            if not got:
                raise SystemExit(f"{tag['name']}: 상자 {box} 를 덮을 {'·'.join(layers)} 픽셀이 없다")
            x0 = min(x for x, _ in got)
            y0 = min(y for _, y in got)
            rect = (x0, y0, max(x for x, _ in got) - x0 + 1, max(y for _, y in got) - y0 + 1)
            box_keys.setdefault(box, []).append((start, rect))
    slices.append(("pivot", [(0, (0, 0, rig.w, rig.h))], (rig.pivot_x, rig.ground)))
    for name, keys in box_keys.items():
        slices.append((name, keys, None))
    return rig, frames, tags, slices


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("poses")
    ap.add_argument("out")
    ap.add_argument("--preview", help="태그별 GIF 와 전체 시트(4배)를 쓸 폴더")
    a = ap.parse_args()
    spec = json.loads(Path(a.poses).read_text(encoding="utf-8"))
    rig, frames, tags, slices = build(spec)
    write_aseprite(a.out, rig, frames, tags, slices)
    if a.preview:
        if Image is None:
            sys.exit("미리보기에는 Pillow 가 필요하다")
        write_preview(a.preview, rig, frames, tags)
    print(f"{a.out}: 프레임 {len(frames)}, 태그 {len(tags)}, 레이어 {len(rig.layers)}, 상자 {[s[0] for s in slices[1:]]}")


if __name__ == "__main__":
    main()
