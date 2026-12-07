-- 스프라이트 애니메이션 테스트 고정 데이터(hero.aseprite → hero.png·hero.json)를 만든다. 다시 만들 때(이 폴더에서):
--   Aseprite -b --script-param out=hero.aseprite --script make_hero.lua
--   Aseprite -b hero.aseprite --sheet hero.png --data hero.json --format json-hash --list-tags --list-slices --sheet-pack --trim --border-padding 2 --shape-padding 4
-- 프레임 6개(길이가 틱 레이트와 맞지 않는 것 포함), 방향·반복이 다른 태그 다섯, pivot 슬라이스가 든다
local out = app.params["out"]
local spr = Sprite(16, 24, ColorMode.RGB)
for i = 2, 6 do spr:newEmptyFrame() end
local durations = { 0.1, 0.25, 0.05, 0.05, 0.08, 0.12 }
for i = 1, 6 do
  spr.frames[i].duration = durations[i]
  local img = Image(16, 24, ColorMode.RGB)
  -- 프레임마다 다른 자리에 픽셀마다 색이 다른 5x3 직사각형(트림 결과가 프레임마다 다르고, 뒤집으면 그림이 달라진다)
  for y = 0, 2 do for x = 0, 4 do
    img:drawPixel(i + x, 4 + i * 2 + y, app.pixelColor.rgba(40 * i, 20 + 50 * x, 40 + 80 * y, 255))
  end end
  spr:newCel(spr.layers[1], i, img, Point(0, 0))
end
local function tag(name, from, to, dir, repeats)
  local t = spr:newTag(from, to)
  t.name = name
  t.aniDir = dir
  if repeats then t.repeats = repeats end
  return t
end
tag("idle", 1, 2, AniDir.FORWARD)
tag("run", 3, 6, AniDir.PING_PONG)
tag("hit", 5, 6, AniDir.FORWARD, 1)
tag("back", 3, 5, AniDir.REVERSE, 2)
tag("ppr", 3, 5, AniDir.PING_PONG_REVERSE, 3)
local s = spr:newSlice(Rectangle(4, 20, 8, 4))
s.name = "pivot"
s.pivot = Point(4, 3)
spr:saveAs(out)
