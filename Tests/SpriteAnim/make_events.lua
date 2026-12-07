-- 프레임 이벤트·판정 상자 테스트 고정 데이터(events.aseprite → events.png·events.json)를 만든다. 다시 만들 때(이 폴더에서):
--   Aseprite -b --script-param out=events.aseprite --script make_events.lua
--   Aseprite -b events.aseprite --sheet events.png --data events.json --format json-hash --list-tags --list-slices --list-layers --sheet-pack --trim --border-padding 2 --shape-padding 4
-- 프레임 4개(둘째는 틱보다 짧아 배속 1 에서 그려지지 않고 지나간다), 그림 레이어와 그림 없는 셀만 있는 이벤트 레이어의 셀 사용자 데이터(쉼표·공백 구분),
-- 태그 둘(swing, 한 프레임짜리 hold), pivot 슬라이스와 상자 슬라이스 둘(attack 은 같은 이름 이벤트가 있고 shield 는 없다)이 든다
local out = app.params["out"]
local spr = Sprite(16, 24, ColorMode.RGB)
for i = 2, 4 do spr:newEmptyFrame() end
local durations = { 0.11, 0.005, 0.1, 0.1 }
local art = spr.layers[1]
art.name = "art"
local events = spr:newLayer()
events.name = "events"
local artData = { "step", nil, "step", nil }
local eventData = { nil, "attack, swing", "attack", nil }
for i = 1, 4 do
  spr.frames[i].duration = durations[i]
  local img = Image(16, 24, ColorMode.RGB)
  for y = 0, 3 do for x = 0, 5 do
    img:drawPixel(4 + x + i, 10 + y, app.pixelColor.rgba(60 * i, 40 + 30 * x, 50 + 60 * y, 255))
  end end
  local cel = spr:newCel(art, i, img, Point(0, 0))
  if artData[i] then cel.data = artData[i] end
  if eventData[i] then spr:newCel(events, i).data = eventData[i] end
end
local swing = spr:newTag(1, 4)
swing.name = "swing"
local hold = spr:newTag(3, 3)
hold.name = "hold"
local pivot = spr:newSlice(Rectangle(0, 0, 16, 24))
pivot.name = "pivot"
pivot.pivot = Point(8, 24)
local attack = spr:newSlice(Rectangle(10, 8, 6, 5))
attack.name = "attack"
attack.color = Color { r = 255, g = 64, b = 64 }
local shield = spr:newSlice(Rectangle(0, 4, 4, 10))
shield.name = "shield"
spr:saveAs(out)
