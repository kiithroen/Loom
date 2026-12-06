"""탑다운 아틀라스의 연출(FX) 스프라이트를 픽셀 단위로 그려 넣고 영역 표를 C++ 헤더로 쓴다.

연출은 기준점(플레이어·적·투사체 중심)을 가운데 둔 캔버스에 그린 뒤 그린 픽셀만 남게 잘라 아틀라스 빈자리에 채운다.
잘라 낸 사각형과 기준점(사각형 왼쪽 위에서 잰 위치)은 Game/TopView/AtlasFx.h 로 나간다.
화면 각도는 y 가 아래로 자라는 화면 좌표의 도(0 = 동쪽, 90 = 남쪽)다.
"""

import math

# 칼 색 변형. 테두리는 늘 흰색이고 몸통·흐린 픽셀만 바뀐다(흰 칼, 풀피 청록 칼, 패링 카운터 금빛 칼)
BLADE_COLORS = [
    {"rim": "W", "body": "w", "dim": "5"},
    {"rim": "W", "body": "c", "dim": "B"},
    {"rim": "W", "body": "g", "dim": "o"},
]


class Canvas:
    """size x size 캔버스. 가운데 (size/2, size/2) 는 픽셀 모서리이고 기준점이다"""

    def __init__(self, size):
        self.size = size
        self.c = size // 2
        self.px = {}

    def put(self, x, y, ch):
        if ch and 0 <= x < self.size and 0 <= y < self.size:
            self.px[(x, y)] = ch

    def put_rel(self, ox, oy, ch):
        # 기준점에서 (ox, oy) 만큼 떨어진 픽셀(왼쪽 위 모서리 기준)
        self.put(self.c + ox, self.c + oy, ch)

    def pixels(self):
        # (x, y, 픽셀 중심의 기준점 상대 좌표 dx, dy)
        for y in range(self.size):
            for x in range(self.size):
                yield x, y, x + 0.5 - self.c, y + 0.5 - self.c

    def rot90(self):
        # 시계 방향 90도(동쪽을 향한 그림이 남쪽을 향한다)
        out = Canvas(self.size)
        for (x, y), ch in self.px.items():
            out.px[(2 * self.c - 1 - y, x)] = ch
        return out


def checker(x, y):
    return (x + y) % 2 == 0


def in_span(ang, a0, span):
    d = (ang - a0) % 360.0
    return d <= span, d


def ray(cv, angle, r0, r1, ch_fn, width=1):
    # 기준점에서 angle 방향으로 r0~r1 사이 픽셀을 칠한다. width 2 면 바깥쪽(시계 방향 옆)에 한 줄 더 칠한다
    ca, sa = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    seen = set()
    t = r0
    while t <= r1:
        x = math.floor(cv.c + ca * t)
        y = math.floor(cv.c + sa * t)
        if (x, y) not in seen:
            seen.add((x, y))
            cv.put(x, y, ch_fn(t))
            if width >= 2:
                nx = math.floor(cv.c + ca * t - sa * 1.0)
                ny = math.floor(cv.c + sa * t + ca * 1.0)
                if (nx, ny) not in seen:
                    cv.put(nx, ny, ch_fn(t))
        t += 0.35


def smear(size, r_out, thick_max, tail, lead, colors, blade_w=1, fade=False, blade=True):
    """칼날이 tail 에서 lead 로 쓸고 간 초승달 띠. 바깥 반지름 r_out 에 붙어 있고, 꼬리에서 가늘다가 칼날 쪽에서
    thick_max 까지 두꺼워진다. 바깥 한 줄은 흰 테두리, 안쪽은 몸통·흐린 색이고 꼬리는 체크무늬로 흩어진다"""
    cv = Canvas(size)
    lo, hi = min(tail, lead), max(tail, lead)
    span = hi - lo
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx, dy)
        if r > r_out:
            continue
        ang = math.degrees(math.atan2(dy, dx))
        ok, d = in_span(ang, lo, span)
        if not ok:
            continue
        u = d / span if lead >= tail else 1.0 - d / span  # 1 = lead
        thick = thick_max * (0.2 + 0.8 * min(1.0, u / 0.8) ** 1.4)
        depth = r_out - r  # 바깥에서 잰 깊이
        if depth > thick:
            continue
        if fade:
            if depth < thick * 0.6 and checker(x, y):
                cv.put(x, y, colors["body"] if u > 0.5 else colors["dim"])
            continue
        if depth < 1.2:
            ch = colors["rim"] if u > 0.25 else (colors["body"] if checker(x, y) else None)
        elif depth < thick * 0.6:
            ch = colors["body"] if u > 0.35 else (colors["dim"] if checker(x, y) else None)
        else:
            ch = colors["dim"] if (u > 0.55 or checker(x, y)) else None
        cv.put(x, y, ch)
    if blade:
        ray(cv, lead, 3.5, r_out + 0.5,
            lambda t: "n" if t < 6.0 else ("o" if t < 7.0 else "W"),
            width=blade_w)
    return cv


def stab(frame, colors):
    """짧은 칼 찌르기(동쪽). 0 = 내미는 중, 1 = 다 뻗음, 2 = 거둬들임"""
    cv = Canvas(40)
    reach = [11, 15, 13][frame]
    base = reach - 9
    for ox in range(base, reach):
        cv.put_rel(ox, -1, "n" if ox < base + 2 else ("W" if ox >= reach - 1 else colors["rim"]))
        if base + 2 <= ox < reach - 1:
            cv.put_rel(ox, 0, colors["body"])
    cv.put_rel(base + 2, -2, "o")
    cv.put_rel(base + 2, 0, "o")
    # 속도선: 칼 위아래로 뒤에 남는 줄
    line_from = [2, 3, 6][frame]
    line_to = [base + 1, reach - 3, reach - 4][frame]
    for oy in (-4, 2):
        for ox in range(line_from, line_to):
            if frame == 2 and not checker(ox, oy):
                continue
            cv.put_rel(ox, oy, colors["dim"] if ox < (line_from + line_to) // 2 else colors["body"])
    if frame == 1:
        for ox, oy in [(reach, -1), (reach + 1, -1), (reach, -2), (reach, 0)]:
            cv.put_rel(ox, oy, "W")
    return cv


def spear():
    """창(동쪽). 기준점에서 촉 끝이 +10 픽셀이다. 자루는 플레이어 몸 뒤로 들어간다"""
    cv = Canvas(64)
    for ox in range(-16, 4):
        cv.put_rel(ox, -1, "o" if ox % 5 == 0 else "n")
        cv.put_rel(ox, 0, "n")
    head = ["W", "W", "w", "w", "w", "W"]
    rows = {4: (-2, 1), 5: (-2, 1), 6: (-2, 1), 7: (-1, 0), 8: (-1, 0), 9: (-1, 0)}
    for i, ox in enumerate(range(4, 10)):
        y0, y1 = rows[ox]
        for oy in range(y0, y1 + 1):
            cv.put_rel(ox, oy, "W" if oy == -1 else head[i])
    cv.put_rel(3, -2, "g")
    cv.put_rel(3, 1, "g")
    return cv


def bow(drawn):
    """활(동쪽). 활 몸은 기준점 앞 +9 픽셀 근처에 세워 들고, drawn 이면 시위를 당겨 화살을 건다"""
    cv = Canvas(40)
    limb = {}
    for oy in range(-7, 7):
        t = (oy + 0.5) / 7.0
        ox = 9 + round(3.0 * math.cos(t * math.pi / 2))
        limb[oy] = ox
        cv.put_rel(ox, oy, "o" if abs(oy + 0.5) > 5.5 else "n")
        cv.put_rel(ox + 1, oy, "n" if abs(oy + 0.5) < 5.5 else None)
    tip_x = limb[-7]
    if drawn:
        for oy in range(-7, 7):
            pull = 4 + round(abs(oy + 0.5) / 7.0 * (tip_x - 4))
            cv.put_rel(pull, oy, "w")
        for ox in range(4, 16):
            cv.put_rel(ox, -1 if ox < 14 else -1, "w" if ox < 14 else "W")
        cv.put_rel(14, -2, "W")
        cv.put_rel(14, 0, "W")
        cv.put_rel(3, -2, "R")
        cv.put_rel(3, 0, "R")
    else:
        for oy in range(-7, 7):
            cv.put_rel(tip_x, oy, "w")
    return cv


def charge_blade(colors):
    """앞으로 겨눈 칼(동쪽). 자루는 기준점 앞 4 픽셀부터, 칼끝은 +16 픽셀이다"""
    cv = Canvas(40)
    for ox in range(4, 7):
        cv.put_rel(ox, -1, "n")
    for oy in (-3, -2, -1, 0, 1):
        cv.put_rel(7, oy, "o")
    for ox in range(8, 16):
        cv.put_rel(ox, -2, colors["rim"])
        cv.put_rel(ox, -1, "W")
        cv.put_rel(ox, 0, colors["body"])
    cv.put_rel(16, -1, "W")
    return cv


def disc(radius, ch, core=None, dither=False):
    size = int(math.ceil(radius)) * 2 + 4
    cv = Canvas(size)
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx, dy)
        if r <= radius:
            if dither and r > radius * 0.5 and not checker(x, y):
                continue
            cv.put(x, y, core if core and r <= radius * 0.45 else ch)
    return cv


def ring(radius, ch="W"):
    """두께 1 픽셀 원. 계단 모서리에 겹친 픽셀은 덜어 낸다"""
    size = radius * 2 + 4
    cv = Canvas(size)
    for x, y, dx, dy in cv.pixels():
        if abs(math.hypot(dx, dy) - radius) < 0.5:
            cv.put(x, y, ch)
    thin = []
    for (x, y) in list(cv.px):
        h = (x - 1, y) in cv.px or (x + 1, y) in cv.px
        v = (x, y - 1) in cv.px or (x, y + 1) in cv.px
        dx, dy = x + 0.5 - cv.c, y + 0.5 - cv.c
        if h and v and math.hypot(dx, dy) < radius:
            thin.append((x, y))
    for p in thin:
        del cv.px[p]
    return cv


def spin_frame(k):
    """회전 베기 8 장 중 k 번째. 칼끝은 남쪽에서 시작해 45도씩 각도가 줄어드는 쪽으로 돈다"""
    lead = 90.0 - 45.0 * k
    span = [70, 110, 150, 170, 170, 170, 170, 170][k]
    colors = {"rim": "W", "body": "c", "dim": "B"}
    return smear(72, 32, 10, lead + span, lead, colors)


def strike_arc(direction8, radius):
    """적 근접 공격 초승달. 8 방향 중 하나로 사거리 끝 띠를 그린다. 흰색으로 그리고 색은 그릴 때 입힌다"""
    cv = Canvas(radius * 2 + 4)
    center = 45.0 * direction8
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx, dy)
        if r < radius - 5 or r > radius:
            continue
        ang = math.degrees(math.atan2(dy, dx))
        off = (ang - center + 180.0) % 360.0 - 180.0
        if abs(off) > 55.0:
            continue
        edge = abs(off) / 55.0
        v = (r - (radius - 5)) / 5.0
        if v >= 0.6 and edge < 0.8:
            cv.put(x, y, "W")
        elif v >= 0.6 or (edge < 0.6 and v >= 0.2):
            cv.put(x, y, "W" if checker(x, y) else None)
    return cv


def cross(arm, ch, diag_ratio, core=None, core_size=0):
    size = arm * 2 + 4
    cv = Canvas(size)
    for o in range(-arm, arm):
        cv.put_rel(o, -1, ch)
        cv.put_rel(o, 0, ch)
        cv.put_rel(-1, o, ch)
        cv.put_rel(0, o, ch)
    d = max(1, round(arm * diag_ratio))
    for i in range(1, d + 1):
        for sx, sy in [(1, 1), (-1, 1), (1, -1), (-1, -1)]:
            cv.put_rel(sx * i - (1 if sx < 0 else 0), sy * i - (1 if sy < 0 else 0), ch)
    if core:
        for oy in range(-core_size, core_size):
            for ox in range(-core_size, core_size):
                cv.put_rel(ox, oy, core)
    return cv


def spark(direction8, long):
    """튀는 불꽃 줄. 기준점이 머리이고 꼬리는 움직이는 반대쪽이다. 흰색으로 그리고 색은 그릴 때 입힌다"""
    cv = Canvas(16)
    ang = math.radians(45.0 * direction8 + 180.0)
    length = 4.0 if long else 2.0
    t = 0.0
    while t <= length:
        x = math.floor(cv.c + 0.01 + math.cos(ang) * t)
        y = math.floor(cv.c + 0.01 + math.sin(ang) * t)
        cv.put(x, y, "W")
        if long:
            cv.put(x + (0 if direction8 % 4 == 0 else 1), y + (1 if direction8 % 4 == 0 else 0), "W")
        t += 0.4
    return cv


def dust(frame):
    radius = [1.2, 2.2, 3.2][frame]
    return disc(radius, "5", dither=frame == 2)


def exclaim():
    cv = Canvas(16)
    for oy in range(-6, 1):
        for ox in range(-2, 2):
            cv.put_rel(ox, oy, "0")
    for oy in range(-5, 0):
        cv.put_rel(-1, oy, "R")
        cv.put_rel(0, oy, "R")
    for oy in range(2, 5):
        for ox in range(-2, 2):
            cv.put_rel(ox, oy, "0")
    cv.put_rel(-1, 3, "R")
    cv.put_rel(0, 3, "R")
    return cv


def shield_bar():
    """가드 방패 막대(동쪽). 기준점 앞 7~9 픽셀에 세운다. 흰색 두 단계로 그리고 색은 그릴 때 입힌다"""
    cv = Canvas(24)
    for oy in range(-5, 5):
        end = oy in (-5, 4)
        cv.put_rel(7, oy, None if end else "w")
        cv.put_rel(8, oy, "W")
        cv.put_rel(9, oy, "w" if not end else None)
    return cv


def buckler_body():
    """버클러 방패 몸통(동쪽). 기준점 앞 8 픽셀이 방패 중심이다"""
    cv = Canvas(32)
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx - 8.5, dy - 0.5)
        if r <= 3.6:
            cv.put(x, y, "g" if r < 1.2 else ("B" if dx - 8.5 + dy - 0.5 < -1.0 else "b"))
    return cv


def buckler_rim():
    cv = Canvas(32)
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx - 8.5, dy - 0.5)
        if 3.6 < r <= 4.6:
            cv.put(x, y, "W")
    return cv


def beam(direction8, color):
    """검기 초승달. 앞쪽으로 부푼 활 모양이고 뒤에 체크무늬 잔상이 남는다"""
    cv = Canvas(24)
    ang = math.radians(45.0 * direction8)
    fx, fy = math.cos(ang), math.sin(ang)
    for x, y, dx, dy in cv.pixels():
        # 앞 방향 축(a)과 옆 축(b)으로 돌린 좌표
        a = dx * fx + dy * fy
        b = -dx * fy + dy * fx
        outer = math.hypot(a + 2.0, b) <= 6.2
        inner = math.hypot(a + 4.5, b) <= 5.6
        front = a + 2.0 > -1.5
        if outer and not inner and front:
            rim = math.hypot(a + 2.0, b) > 5.2
            cv.put(x, y, "W" if rim else color)
        else:
            ta = a + 3.0
            if math.hypot(ta + 2.0, b) <= 5.5 and not math.hypot(ta + 4.5, b) <= 5.6 and ta + 2.0 > -1.5:
                if checker(x, y):
                    cv.put(x, y, color)
    return cv


def arrow(direction8, reflected):
    """화살. 기준점이 화살 가운데이고 촉이 나는 쪽을 향한다. 적 화살은 붉은 촉·흰 대, 되받아친 화살은 금빛이다"""
    head, shaft, fletch = ("g", "W", "c") if reflected else ("R", "w", "o")
    cv = Canvas(16)
    ang = math.radians(45.0 * direction8)
    fx, fy = math.cos(ang), math.sin(ang)
    diagonal = direction8 % 2 == 1
    half = 0.5 if diagonal else 1.0
    tip = 4.5 if diagonal else 5.0
    for x, y, dx, dy in cv.pixels():
        # 나는 방향 축(a)과 옆 축(b)으로 돌린 좌표
        a = dx * fx + dy * fy
        b = abs(-dx * fy + dy * fx)
        if 2.0 <= a <= 6.0 and b <= (6.0 - a) * 0.5 + 0.3:
            cv.put(x, y, "W" if a >= tip else head)
        elif -5.0 <= a < 2.0 and b <= half:
            cv.put(x, y, shaft)
        elif -6.0 <= a <= -3.5 and half < b <= half + 1.0:
            cv.put(x, y, fletch)
    return cv


def blob():
    cv = Canvas(16)
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx, dy + 0.5)
        if r <= 5.6:
            cv.put(x, y, "0" if r > 4.7 else ("5" if dy > 1.5 else "w"))
    cv.put_rel(-2, -2, "0")
    cv.put_rel(1, -2, "0")
    return cv


def dialog_arrow():
    cv = Canvas(16)
    rows = ["ggggggg", ".ggggg.", "..ggg..", "...g..."]
    for oy, row in enumerate(rows):
        for ox, ch in enumerate(row):
            if ch != ".":
                cv.put_rel(ox, oy, ch)
    return cv


def crop(cv):
    if not cv.px:
        raise ValueError("빈 스프라이트")
    xs = [x for x, _ in cv.px]
    ys = [y for _, y in cv.px]
    x0, y0 = min(xs), min(ys)
    w, h = max(xs) - x0 + 1, max(ys) - y0 + 1
    grid = [[None] * w for _ in range(h)]
    for (x, y), ch in cv.px.items():
        grid[y - y0][x - x0] = ch
    return {"grid": grid, "w": w, "h": h, "ax": cv.c - x0, "ay": cv.c - y0}


def east_south(cv):
    return [cv, cv.rot90()]


def build_sprites():
    """이름 -> (설명, 중첩 리스트[캔버스]). 중첩 깊이가 C++ 배열 차원이 된다"""
    sw = []
    gs = []
    st = []
    cb = []
    for colors in BLADE_COLORS:
        frames = [
            smear(44, 17, 6, -80, -25, colors),
            smear(44, 17, 6, -75, 50, colors),
            smear(44, 17, 5, 0, 80, colors, fade=True),
        ]
        sw.append([[f for f in frames], [f.rot90() for f in frames]])
        frames = [
            smear(60, 25, 9, -80, -25, colors, blade_w=2),
            smear(60, 25, 9, -75, 50, colors, blade_w=2),
            smear(60, 25, 8, 0, 80, colors, blade_w=2, fade=True),
        ]
        gs.append([[f for f in frames], [f.rot90() for f in frames]])
        frames = [stab(i, colors) for i in range(3)]
        st.append([[f for f in frames], [f.rot90() for f in frames]])
        cb.append(east_south(charge_blade(colors)))
    return [
        ("kSlash", "검 휘두르기 [칼 색 0 흰·1 청록·2 금][0 동·1 남][프레임]. 동쪽은 위에서 아래로, 남쪽은 동에서 서로 쓴다", sw),
        ("kGreatSlash", "대검 휘두르기. kSlash 와 같은 차원", gs),
        ("kStab", "버클러 찌르기. kSlash 와 같은 차원", st),
        ("kChargeBlade", "차지 중 겨눈 칼 [칼 색][0 동·1 남]", cb),
        ("kSpear", "창 [0 동·1 남]. 기준점에서 촉 끝이 앞 10 픽셀", east_south(spear())),
        ("kBow", "활 [0 동·1 남][0 당김·1 놓음]", [[bow(True), bow(False)], [bow(True).rot90(), bow(False).rot90()]]),
        ("kSpin", "회전 베기 [프레임 8]. 칼끝이 남쪽에서 시작해 동·북·서로 45도씩 돈다", [spin_frame(k) for k in range(8)]),
        ("kRing", "두께 1 원 [반지름 6 + 2i]. 흰색이라 tint 로 색을 입힌다", [ring(6 + 2 * i) for i in range(15)]),
        ("kStrikeArc", "적 근접 공격 초승달 [8 방향: 0 동부터 시계 방향 45도][반지름 24·30·36]. 흰색", [[strike_arc(d, r) for r in (24, 30, 36)] for d in range(8)]),
        ("kGlow", "모으는 빛 [크기 0~2]. 흰색", [disc(1.0, "W"), disc(2.0, "W", core=None), disc(3.0, "W", dither=True)]),
        ("kParryCross", "패링 십자 섬광 [0 큼·1 중간·2 작음]", [cross(15, "g", 0.45, "W", 2), cross(10, "g", 0.45, "W", 1), cross(5, "g", 0.45, "W", 1)]),
        ("kHitStar", "타격 별 [0 큼·1 중간·2 작음]", [cross(6, "W", 0.55), cross(4, "W", 0.55), cross(2, "W", 0.55)]),
        ("kSpark", "불꽃 줄 [8 방향(움직이는 쪽)][0 길고 굵음·1 짧고 가늚]. 흰색", [[spark(d, True), spark(d, False)] for d in range(8)]),
        ("kDust", "먼지 [프레임 0~2, 커지며 흩어짐]", [dust(i) for i in range(3)]),
        ("kExclaim", "패링 불가 예고 느낌표", exclaim()),
        ("kShieldBar", "가드 방패 [0 동·1 남]. 흰색", east_south(shield_bar())),
        ("kBucklerBody", "버클러 방패 몸통 [0 동·1 남]", east_south(buckler_body())),
        ("kBucklerRim", "버클러 방패 테두리 [0 동·1 남]. 흰색", east_south(buckler_rim())),
        ("kBeam", "검기 [0 청록·1 금][8 방향]", [[beam(d, "c") for d in range(8)], [beam(d, "g") for d in range(8)]]),
        ("kArrow", "화살 [0 적·1 되받아침][8 방향]. 기준점이 화살 가운데", [[arrow(d, False) for d in range(8)], [arrow(d, True) for d in range(8)]]),
        ("kBlob", "스프라이트가 없는 적의 대체 몸. 흰색 계열이라 tint 로 색을 입힌다", blob()),
        ("kDialogArrow", "대화창 넘김 화살표. 기준점이 왼쪽 위", dialog_arrow()),
    ]


def flatten(node, out):
    if isinstance(node, Canvas):
        out.append(node)
    else:
        for child in node:
            flatten(child, out)


def pack(sprites, bins):
    """선반 채우기. 높은 것부터 bins(x, y, w, h) 안에 1 픽셀 틈을 두고 놓는다. 같은 입력이면 같은 배치다"""
    order = sorted(range(len(sprites)), key=lambda i: (-sprites[i]["h"], -sprites[i]["w"], i))
    places = [None] * len(sprites)
    bin_index = 0
    bx, by, bw, bh = bins[0]
    cx, cy, shelf_h = bx, by, 0
    for i in order:
        s = sprites[i]
        while True:
            if cx + s["w"] > bx + bw:
                cx, cy, shelf_h = bx, cy + shelf_h + 1, 0
            if cy + s["h"] <= by + bh:
                break
            bin_index += 1
            if bin_index >= len(bins):
                raise ValueError("FX 스프라이트가 아틀라스 빈자리에 다 들어가지 않는다")
            bx, by, bw, bh = bins[bin_index]
            cx, cy, shelf_h = bx, by, 0
        places[i] = (cx, cy)
        cx += s["w"] + 1
        shelf_h = max(shelf_h, s["h"])
    return places


def emit_array(node, regions, it):
    if isinstance(node, Canvas):
        r = regions[next(it)]
        return "{%d, %d, %d, %d, %d, %d}" % r
    return "{" + ", ".join(emit_array(c, regions, it) for c in node) + "}"


def dims(node):
    if isinstance(node, Canvas):
        return []
    return [len(node)] + dims(node[0])


def build(atlas, palette, bins, header_path):
    entries = build_sprites()
    canvases = []
    for _, _, node in entries:
        flatten(node, canvases)
    sprites = [crop(cv) for cv in canvases]
    places = pack(sprites, bins)
    regions = []
    for s, (x, y) in zip(sprites, places):
        for gy, row in enumerate(s["grid"]):
            for gx, ch in enumerate(row):
                if ch:
                    atlas.putpixel((x + gx, y + gy), palette[ch])
        regions.append((x, y, s["w"], s["h"], s["ax"], s["ay"]))

    lines = [
        "// Tools/generate_atlas.py 가 atlas.png 와 함께 만든다. 손으로 고치지 않는다",
        "#pragma once",
        "",
        "namespace game::fx {",
        "",
        "// 아틀라스 픽셀 사각형(x, y, w, h)과 기준점(ax, ay). 기준점은 사각형 왼쪽 위에서 잰 그리기 기준 위치이고 사각형 밖일 수 있다",
        "struct Region {",
        "    int x;",
        "    int y;",
        "    int w;",
        "    int h;",
        "    int ax;",
        "    int ay;",
        "};",
        "",
    ]
    index = 0
    for name, desc, node in entries:
        count = []
        flatten(node, count)
        it = iter(range(index, index + len(count)))
        index += len(count)
        d = dims(node)
        suffix = "".join("[%d]" % n for n in d)
        lines.append("// " + desc)
        lines.append("inline constexpr Region %s%s = %s;" % (name, suffix, emit_array(node, regions, it)))
        lines.append("")
    lines.append("}  // namespace game::fx")
    lines.append("")
    with open(header_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return len(sprites)


def outline(cv, ch="0"):
    """그린 픽셀을 4 방향으로 감싸는 테두리를 더한다"""
    add = set()
    for (x, y) in cv.px:
        for nx, ny in [(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)]:
            if (nx, ny) not in cv.px and 0 <= nx < cv.size and 0 <= ny < cv.size:
                add.add((nx, ny))
    for p in add:
        cv.px[p] = ch
    return cv


def to_cell(cv):
    # 16x16 캔버스를 셀 격자(문자 리스트, 빈칸 '.')로 바꾼다
    return [[cv.px.get((x, y), ".") for x in range(16)] for y in range(16)]


def whirlwind_icon():
    """회전 베기 스킬: 3/4 바퀴 도는 청록 고리와 화살촉. 끝으로 갈수록 희다"""
    cv = Canvas(16)
    for x, y, dx, dy in cv.pixels():
        r = math.hypot(dx, dy)
        ang = math.degrees(math.atan2(dy, dx))
        ok, d = in_span(ang, 200.0, 250.0)
        if ok and 3.6 <= r <= 5.8:
            cv.put(x, y, "W" if d > 190.0 else "c")
    # 화살촉: 고리 끝(90도 = 남쪽에서 조금 지난 곳)에 시계 반대 방향을 향한 삼각형
    for ox, oy in [(-1, 3), (-2, 3), (-3, 3), (-1, 4), (-2, 4), (-3, 4), (-4, 4), (-1, 5), (-2, 5), (-3, 5),
                   (-1, 6), (-2, 6), (-1, 2)]:
        cv.put_rel(ox, oy, "W")
    return to_cell(outline(cv))


def dash_icon():
    """돌진 베기 스킬: 오른쪽을 가리키는 굵은 화살표"""
    rows = [
        "................",
        "................",
        ".......00.......",
        ".......0g0......",
        ".......0gg0.....",
        "00000000ggg0....",
        "0WWWWWWWgggg0...",
        "0wwwwwwwggggW0..",
        "0wwwwwwwgggg0...",
        "00000000ggg0....",
        ".......0gg0.....",
        ".......0g0......",
        ".......00.......",
        "................",
        "................",
        "................",
    ]
    return [list(r) for r in rows]


def flame_icon():
    """불꽃 파도 스킬: 붉은 겉불꽃 안에 주황·금·흰 속불꽃"""
    rows = [
        "................",
        ".......0........",
        "......0R0.......",
        "......0R0..0....",
        ".....0RoR00R0...",
        "..0..0RooR0R0...",
        ".0R00RoogoRR0...",
        ".0RR0RogggoR0...",
        "0RoRRoogggooR0..",
        "0RooooggWggoR0..",
        "0RoogggWWWgoR0..",
        ".0RoggWWWWgR0...",
        "..0RogWWWgR0....",
        "...00RRRRR0.....",
        ".....00000......",
        "................",
    ]
    return [list(r) for r in rows]


def skill_icons():
    # skills.json atlasCol 순서와 무관하게 [회전 베기, 돌진 베기, 불꽃 파도] 순이다
    icons = [whirlwind_icon(), dash_icon(), flame_icon()]
    for icon in icons:
        assert len(icon) == 16 and all(len(row) == 16 for row in icon), "skill icon size"
    return icons
