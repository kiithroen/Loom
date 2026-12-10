// 스프라이트 애니메이션 헤드리스 테스트. Aseprite 가 내보낸 고정 데이터(Tests/SpriteAnim/hero.json)와 작은 시트 JSON 으로
// framework::ParseAsepriteSheet 의 읽기·오류를, 따로 짠 참조 모델(태그를 프레임 순서로 펼치고 길이를 ms × 틱 레이트로 누적)로
// framework::SpriteAnimator 의 프레임 순서·시간·끝남·대기열을, framework::AnimFrameDest 의 피벗·뒤집기 자리를 확인한다

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/SpriteAnim.h"
#include "Framework/WorldSpace.h"
#include "Loom/Json.h"
#include "TestSupport.h"

namespace {

using framework::AnimClip;
using framework::AnimDirection;
using framework::AnimLoop;
using framework::AnimPlayOptions;
using framework::AnimRect;
using loom::JsonValue;
using framework::SpriteAnimator;
using framework::SpriteAnimSet;

bool LoadFixture(SpriteAnimSet& set, std::string& json, std::string& reason) {
    json = ReadAll(fs::path(LOOM_TESTS_DIR) / "SpriteAnim" / "hero.json");
    if (json.empty()) {
        reason = "Tests/SpriteAnim/hero.json 을 읽지 못했다";
        return false;
    }
    std::string error;
    if (!framework::ParseAsepriteSheet(json, set, error)) {
        reason = "고정 데이터를 읽지 못했다: " + error;
        return false;
    }
    return true;
}

int RawInt(const JsonValue& obj, const char* key) {
    int v = -1;
    const JsonValue* p = obj.Find(key);
    if (p != nullptr) {
        p->GetInt(v);
    }
    return v;
}

// 원래 JSON 을 파서 없이 직접 읽어 세트와 맞춰 본다
bool RunFixtureMatchesRawTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadFixture(set, json, reason)) {
        return false;
    }
    JsonValue root;
    std::string error;
    if (!loom::ParseJson(json, root, error)) {
        reason = error;
        return false;
    }
    const JsonValue& frames = *root.Find("frames");
    const JsonValue& meta = *root.Find("meta");
    if (set.frames.size() != frames.Members().size() || set.frames.empty()) {
        reason = "프레임 수가 다르다";
        return false;
    }
    for (size_t i = 0; i < set.frames.size(); ++i) {
        const auto& [key, f] = frames.Members()[i];
        // 해시 형식의 키는 "이름 번호.aseprite" 이고 멤버 순서가 프레임 순서다
        if (key.find(" " + std::to_string(i) + ".") == std::string::npos) {
            reason = "해시 멤버 순서가 프레임 순서가 아니다: " + key;
            return false;
        }
        const JsonValue& rect = *f.Find("frame");
        const JsonValue& placed = *f.Find("spriteSourceSize");
        const framework::AnimFrame& a = set.frames[i];
        if (a.src.x != RawInt(rect, "x") || a.src.y != RawInt(rect, "y") || a.src.w != RawInt(rect, "w") ||
            a.src.h != RawInt(rect, "h") || a.offsetX != RawInt(placed, "x") || a.offsetY != RawInt(placed, "y") ||
            a.durationMs != RawInt(f, "duration")) {
            reason = "프레임 " + std::to_string(i) + " 값이 원래 JSON 과 다르다";
            return false;
        }
        if (set.canvasWidth != RawInt(*f.Find("sourceSize"), "w") || set.canvasHeight != RawInt(*f.Find("sourceSize"), "h")) {
            reason = "캔버스 크기가 다르다";
            return false;
        }
    }
    if (set.sheetWidth != RawInt(*meta.Find("size"), "w") || set.sheetHeight != RawInt(*meta.Find("size"), "h") ||
        set.image != meta.Find("image")->AsString()) {
        reason = "meta 의 size·image 가 다르다";
        return false;
    }
    const JsonValue& tags = *meta.Find("frameTags");
    if (set.clips.size() != tags.Items().size()) {
        reason = "태그 수가 다르다";
        return false;
    }
    const char* directions[] = {"forward", "reverse", "pingpong", "pingpong_reverse"};
    for (size_t i = 0; i < tags.Items().size(); ++i) {
        const JsonValue& t = tags.Items()[i];
        const AnimClip& c = set.clips[i];
        const JsonValue* repeat = t.Find("repeat");
        const int rawRepeat = repeat == nullptr ? 0 : std::stoi(repeat->AsString());
        if (c.name != t.Find("name")->AsString() || c.from != RawInt(t, "from") || c.to != RawInt(t, "to") ||
            t.Find("direction")->AsString() != directions[static_cast<int>(c.direction)] || c.repeat != rawRepeat) {
            reason = "태그 " + c.name + " 값이 원래 JSON 과 다르다";
            return false;
        }
    }
    const JsonValue& key = meta.Find("slices")->Items()[0].Find("keys")->Items()[0];
    if (set.pivotX != RawInt(*key.Find("bounds"), "x") + RawInt(*key.Find("pivot"), "x") ||
        set.pivotY != RawInt(*key.Find("bounds"), "y") + RawInt(*key.Find("pivot"), "y")) {
        reason = "피벗이 슬라이스 bounds + pivot 이 아니다";
        return false;
    }
    // 고정 데이터는 방향 네 가지와 끝없는·끝있는 반복을 모두 담아야 아래 테스트가 의미가 있다
    bool seen[4] = {};
    bool finite = false;
    bool endless = false;
    for (const AnimClip& c : set.clips) {
        seen[static_cast<int>(c.direction)] = true;
        (c.repeat == 0 ? endless : finite) = true;
    }
    if (!(seen[0] && seen[1] && seen[2] && seen[3] && finite && endless)) {
        reason = "고정 데이터의 태그가 방향·반복 경우를 다 담지 않는다";
        return false;
    }
    return true;
}

// 작은 json-array 시트. 오류 테스트가 한 곳씩 바꿔 쓴다
constexpr std::string_view kSmallSheet = R"({"frames":[
 {"filename":"a 0","frame":{"x":0,"y":0,"w":4,"h":4},"rotated":false,"trimmed":false,"spriteSourceSize":{"x":0,"y":0,"w":4,"h":4},"sourceSize":{"w":4,"h":4},"duration":100},
 {"filename":"a 1","frame":{"x":4,"y":0,"w":4,"h":4},"rotated":false,"trimmed":false,"spriteSourceSize":{"x":0,"y":0,"w":4,"h":4},"sourceSize":{"w":4,"h":4},"duration":50}],
 "meta":{"image":"a.png","size":{"w":8,"h":4},
  "frameTags":[{"name":"walk","from":0,"to":1,"direction":"forward","color":"#000000ff"}],
  "slices":[]}})";

std::string Replace(std::string_view text, std::string_view from, std::string_view to, int occurrence = 0) {
    std::string s(text);
    size_t at = s.find(from);
    for (int i = 0; i < occurrence && at != std::string::npos; ++i) {
        at = s.find(from, at + 1);
    }
    if (at == std::string::npos) {
        return "찾지 못함";
    }
    s.replace(at, from.size(), to);
    return s;
}

// 공백으로 나눈 서로 다른 이벤트 이름 count 개
std::string ManyEvents(int count) {
    std::string s;
    for (int i = 0; i < count; ++i) {
        s += "e" + std::to_string(i) + " ";
    }
    return s;
}

bool RunArrayFormatTest(std::string& reason) {
    SpriteAnimSet set;
    std::string error;
    if (!framework::ParseAsepriteSheet(kSmallSheet, set, error)) {
        reason = error;
        return false;
    }
    if (set.frames.size() != 2 || set.frames[1].src.x != 4 || set.frames[1].durationMs != 50 || set.clips.size() != 1 ||
        set.clips[0].repeat != 0 || set.clips[0].direction != AnimDirection::Forward) {
        reason = "json-array 프레임·태그를 순서대로 읽지 못했다";
        return false;
    }
    if (set.pivotX != set.canvasWidth / 2 || set.pivotY != set.canvasHeight / 2) {
        reason = "피벗 슬라이스가 없으면 캔버스 가운데여야 한다";
        return false;
    }
    const std::string withPivot =
        Replace(kSmallSheet, R"("slices":[])",
                R"("slices":[{"name":"other","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":1,"h":1},"pivot":{"x":0,"y":0}}]},)"
                R"({"name":"pivot","keys":[{"frame":0,"bounds":{"x":1,"y":2,"w":2,"h":2},"pivot":{"x":1,"y":1}}]}])");
    if (!framework::ParseAsepriteSheet(withPivot, set, error) || set.pivotX != 2 || set.pivotY != 3) {
        reason = "피벗 슬라이스의 bounds + pivot 을 쓰지 않았다: " + error;
        return false;
    }
    const std::string withRepeat = Replace(kSmallSheet, R"("direction":"forward")", R"("direction":"pingpong","repeat":3)");
    if (!framework::ParseAsepriteSheet(withRepeat, set, error) || set.clips[0].repeat != 3) {
        reason = "숫자 repeat 를 읽지 못했다: " + error;
        return false;
    }
    return true;
}

bool RunErrorsTest(std::string& reason) {
    struct Case {
        std::string json;
        std::string_view prefix;
    };
    const Case cases[] = {
        {Replace(kSmallSheet, R"("rotated":false)", R"("rotated":true)"), "frames[0]"},
        {Replace(kSmallSheet, R"("x":4,"y":0)", R"("x":5,"y":0)"), "frames[1]"},
        {Replace(kSmallSheet, R"("duration":50)", R"("duration":0)"), "frames[1]"},
        {Replace(kSmallSheet, R"("sourceSize":{"w":4,"h":4})", R"("sourceSize":{"w":5,"h":4})", 1), "frames[1]"},
        {Replace(kSmallSheet, R"("spriteSourceSize":{"x":0,"y":0,"w":4,"h":4})",
                 R"("spriteSourceSize":{"x":1,"y":0,"w":4,"h":4})"), "frames[0]"},
        {Replace(kSmallSheet, R"("to":1)", R"("to":2)"), "meta.frameTags[0]"},
        {Replace(kSmallSheet, R"("direction":"forward")", R"("direction":"sideways")"), "meta.frameTags[0]"},
        {Replace(kSmallSheet, R"("direction":"forward")", R"("direction":"forward","repeat":"-1")"), "meta.frameTags[0]"},
        {Replace(kSmallSheet, R"("color":"#000000ff"})",
                 R"("color":"#000000ff"},{"name":"walk","from":1,"to":1,"direction":"forward"})"), "meta.frameTags[1]"},
        {Replace(kSmallSheet, R"("slices":[])",
                 R"("slices":[{"name":"pivot","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":2,"h":2}}]}])"), "meta.slices[0]"},
        {Replace(kSmallSheet, R"("image":"a.png")", R"("image":"C:/a.png")"), "meta"},
        {Replace(kSmallSheet, R"("image":"a.png")", R"("image":"/a.png")"), "meta"},
        {Replace(kSmallSheet, R"("size":{"w":8,"h":4})", R"("size":{"w":8})"), "meta.size"},
        {R"({"frames":[],"meta":{"size":{"w":8,"h":4}}})", "frames"},
        {R"({"frames":)", "1:"},
        // 프레임 이벤트(셀 사용자 데이터)
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":{},"slices":[])"), "meta"},
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":[3],"slices":[])"), "meta.layers[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":[{"name":"a","cels":{}}],"slices":[])"), "meta.layers[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":[{"name":"a","cels":[{"frame":2,"data":"hit"}]}],"slices":[])"),
         "meta.layers[0].cels[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":[{"name":"a","cels":[{"frame":-1}]}],"slices":[])"),
         "meta.layers[0].cels[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("layers":[{"name":"a","cels":[{"frame":0,"data":7}]}],"slices":[])"),
         "meta.layers[0].cels[0]"},
        {Replace(kSmallSheet, R"("slices":[])",
                 R"("layers":[{"name":"a","cels":[{"frame":0,"data":")" + ManyEvents(framework::kMaxAnimEvents) +
                     R"("},{"frame":1,"data":"one more"}]}],"slices":[])"),
         "meta.layers[0].cels[1]"},
        // 판정 상자(피벗 밖 슬라이스)
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[4])"), "meta.slices[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"keys":[]}])"), "meta.slices[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":1,"h":1}}]}])"),
         "meta.slices[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"hit"}])"), "meta.slices[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"hit","keys":[]}])"), "meta.slices[0]"},
        {Replace(kSmallSheet, R"("slices":[])",
                 R"("slices":[{"name":"hit","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":1,"h":1}}]},)"
                 R"({"name":"hit","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":1,"h":1}}]}])"),
         "meta.slices[1]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"hit","keys":[{"frame":2,"bounds":{"x":0,"y":0,"w":1,"h":1}}]}])"),
         "meta.slices[0].keys[0]"},
        {Replace(kSmallSheet, R"("slices":[])",
                 R"("slices":[{"name":"hit","keys":[{"frame":1,"bounds":{"x":0,"y":0,"w":1,"h":1}},)"
                 R"({"frame":1,"bounds":{"x":0,"y":0,"w":2,"h":1}}]}])"),
         "meta.slices[0].keys[1]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"hit","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":-1,"h":1}}]}])"),
         "meta.slices[0].keys[0]"},
        {Replace(kSmallSheet, R"("slices":[])", R"("slices":[{"name":"hit","keys":[{"frame":0,"bounds":{"x":0,"y":0}}]}])"),
         "meta.slices[0].keys[0].bounds"},
    };
    {
        SpriteAnimSet set;
        std::string error;
        if (!framework::ParseAsepriteSheet(kSmallSheet, set, error)) {
            reason = "바꾸기 전 시트가 읽혀야 한다: " + error;
            return false;
        }
    }
    for (const Case& c : cases) {
        SpriteAnimSet set;
        set.image = "그대로";
        std::string error;
        if (framework::ParseAsepriteSheet(c.json, set, error)) {
            reason = "실패해야 하는데 성공했다(기대 위치 " + std::string(c.prefix) + ")";
            return false;
        }
        if (error.compare(0, c.prefix.size(), c.prefix) != 0) {
            reason = "오류 위치가 " + std::string(c.prefix) + " 가 아니다: " + error;
            return false;
        }
        if (set.image != "그대로") {
            reason = "실패했는데 out 이 바뀌었다";
            return false;
        }
    }
    return true;
}

// 참조 모델: 한 태그를 재생 규칙대로 펼친 프레임 순서. legStarts 는 두 번째 구간부터 각 구간의 첫 원소 위치다
struct Expanded {
    std::vector<int> order;
    std::vector<size_t> legStarts;
    bool finite = false;
};

int LegsFor(const AnimClip& c, AnimLoop loop) {
    const bool pingpong = c.direction == AnimDirection::PingPong || c.direction == AnimDirection::PingPongReverse;
    switch (loop) {
        case AnimLoop::Loop: return -1;
        case AnimLoop::Once: return pingpong ? 2 : 1;
        case AnimLoop::Default: return c.repeat == 0 ? -1 : c.repeat;
    }
    return -1;
}

void AppendClip(const AnimClip& c, AnimLoop loop, size_t limit, Expanded& out) {
    const bool pingpong = c.direction == AnimDirection::PingPong || c.direction == AnimDirection::PingPongReverse;
    bool forward = c.direction == AnimDirection::Forward || c.direction == AnimDirection::PingPong;
    const int legs = LegsFor(c, loop);
    const size_t begin = out.order.size();
    for (int leg = 0; (legs < 0 || leg < legs) && out.order.size() < limit; ++leg) {
        std::vector<int> pass;
        for (int i = 0; i <= c.to - c.from; ++i) {
            pass.push_back(forward ? c.from + i : c.to - i);
        }
        // 핑퐁은 꺾는 프레임을 앞 구간 끝에서 이미 보였다(프레임이 하나면 다시 보인다)
        const size_t skip = (pingpong && leg > 0 && c.from != c.to) ? 1 : 0;
        if (leg > 0) {
            out.legStarts.push_back(out.order.size());
        }
        out.order.insert(out.order.end(), pass.begin() + static_cast<long>(skip), pass.end());
        if (pingpong) {
            forward = !forward;
        }
    }
    if (out.order.size() > limit) {
        out.order.resize(limit);
    }
    out.finite = legs >= 0;
    (void)begin;
}

// expanded 를 재생할 때 시각 elapsed(ms × 틱 레이트)에 보일 위치. finite 이고 끝을 지났으면 order.size()
size_t IndexAt(const SpriteAnimSet& set, const std::vector<int>& order, int64_t elapsed) {
    int64_t end = 0;
    for (size_t i = 0; i < order.size(); ++i) {
        end += static_cast<int64_t>(set.frames[static_cast<size_t>(order[i])].durationMs) * framework::kTickRate;
        if (elapsed < end) {
            return i;
        }
    }
    return order.size();
}

// Play(a) 다음 Queue(b)(b 가 비면 없음)를 같은 틱에 부르고 매 틱 Step 한 결과를 참조 모델과 맞춘다
bool CheckAgainstModel(const SpriteAnimSet& set, std::string_view a, AnimLoop loopA, std::string_view b, float speed,
                       int ticks, std::string& reason) {
    const int clipA = set.FindClip(a);
    const int clipB = b.empty() ? -1 : set.FindClip(b);
    Expanded first;
    AppendClip(set.clips[static_cast<size_t>(clipA)], loopA, 100000, first);
    Expanded all = first;
    if (clipB >= 0 && first.finite) {
        Expanded second;
        AppendClip(set.clips[static_cast<size_t>(clipB)], AnimLoop::Default, 100000, second);
        for (size_t s : second.legStarts) {
            all.legStarts.push_back(s + first.order.size());
        }
        all.order.insert(all.order.end(), second.order.begin(), second.order.end());
        all.finite = second.finite;
    }
    const size_t switchAt = first.order.size();  // 대기열 태그의 첫 원소 위치

    SpriteAnimator anim(&set);
    AnimPlayOptions options;
    options.loop = loopA;
    options.speed = speed;
    anim.Play(a, options);
    if (clipB >= 0) {
        AnimPlayOptions queued;
        queued.speed = speed;
        anim.Queue(b, queued);
    }
    const int64_t perTick = static_cast<int64_t>(speed * 1000.0f + 0.5f);
    const std::string label = std::string(a) + (b.empty() ? "" : " → " + std::string(b)) + " 배속 " + std::to_string(speed);
    size_t previous = 0;
    for (int t = 0; t < ticks; ++t) {
        anim.Step();
        const int64_t elapsed = perTick * t;  // 시작 틱(t = 0)은 시간을 더하지 않는다
        const size_t index = IndexAt(set, all.order, elapsed);
        const bool ended = all.finite && index >= all.order.size();
        const int expectedFrame = all.order[std::min(index, all.order.size() - 1)];
        if (anim.Frame() != expectedFrame || anim.IsFinished() != ended || anim.IsPlaying() == ended) {
            reason = label + ": 틱 " + std::to_string(t) + " 프레임 " + std::to_string(anim.Frame()) + " (기대 " +
                     std::to_string(expectedFrame) + "), 끝남 " + std::to_string(anim.IsFinished());
            return false;
        }
        const bool finishedNow = (clipB >= 0 && first.finite && previous < switchAt && index >= switchAt) ||
                                 (ended && t > 0 && previous < all.order.size());
        bool loopedNow = false;
        for (size_t s : all.legStarts) {
            loopedNow = loopedNow || (t > 0 && previous < s && index >= s);
        }
        if (anim.JustFinished() != finishedNow || anim.JustLooped() != loopedNow) {
            reason = label + ": 틱 " + std::to_string(t) + " JustFinished " + std::to_string(anim.JustFinished()) +
                     " (기대 " + std::to_string(finishedNow) + "), JustLooped " + std::to_string(anim.JustLooped()) +
                     " (기대 " + std::to_string(loopedNow) + ")";
            return false;
        }
        const std::string_view expectedClip = (clipB >= 0 && index >= switchAt) ? b : a;
        if (anim.Current() != expectedClip) {
            reason = label + ": 틱 " + std::to_string(t) + " 태그 " + std::string(anim.Current());
            return false;
        }
        // 들어선 원소: 시작 틱은 첫 원소, 그 뒤는 지난 틱 위치 다음부터 지금 위치까지(끝났으면 마지막 원소까지)
        uint64_t entered = 0;
        const size_t enterTo = std::min(index, all.order.size() - 1);
        for (size_t i = t == 0 ? 0 : previous + 1; i <= enterTo; ++i) {
            entered |= set.frames[static_cast<size_t>(all.order[i])].events;
        }
        if (anim.EnteredEvents() != entered || anim.FrameEvents() != set.frames[static_cast<size_t>(expectedFrame)].events) {
            reason = label + ": 틱 " + std::to_string(t) + " 들어선 이벤트 " + std::to_string(anim.EnteredEvents()) + " (기대 " +
                     std::to_string(entered) + "), 지금 프레임 이벤트 " + std::to_string(anim.FrameEvents());
            return false;
        }
        previous = index;
    }
    return true;
}

bool RunSequenceModelTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadFixture(set, json, reason)) {
        return false;
    }
    const AnimLoop loops[] = {AnimLoop::Default, AnimLoop::Loop, AnimLoop::Once};
    const float speeds[] = {1.0f, 0.5f, 3.0f};
    for (const AnimClip& c : set.clips) {
        for (AnimLoop loop : loops) {
            for (float speed : speeds) {
                if (!CheckAgainstModel(set, c.name, loop, "", speed, 400, reason)) {
                    return false;
                }
            }
        }
    }
    // 끝이 있는 태그 뒤의 대기열 태그는 남은 시간을 이어서 쓴다
    for (const AnimClip& a : set.clips) {
        for (const AnimClip& b : set.clips) {
            if (!CheckAgainstModel(set, a.name, AnimLoop::Once, b.name, 1.0f, 300, reason)) {
                return false;
            }
        }
    }
    return true;
}

// 바뀐 프레임만 모은 순서(Aseprite 재생 규칙: 반복은 한 방향 통과 수, 핑퐁은 꺾는 프레임을 한 번만 보인다)
std::vector<int> ShownOrder(const SpriteAnimSet& set, std::string_view name, AnimLoop loop, size_t count) {
    SpriteAnimator anim(&set);
    AnimPlayOptions options;
    options.loop = loop;
    anim.Play(name, options);
    std::vector<int> order{anim.Frame()};
    for (int t = 0; t < 2000 && order.size() < count && !anim.IsFinished(); ++t) {
        anim.Step();
        if (anim.FrameChanged()) {
            order.push_back(anim.Frame());
        }
    }
    return order;
}

bool RunAsepriteOrderTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadFixture(set, json, reason)) {
        return false;
    }
    struct Case {
        const char* name;
        AnimLoop loop;
        std::vector<int> clipOrder;  // 태그 from 기준 위치
    };
    // 고정 데이터 태그: run 2..5 핑퐁, back 2..4 역방향 2회, ppr 2..4 역핑퐁 3회, hit 4..5 정방향 1회
    const Case cases[] = {
        {"run", AnimLoop::Default, {0, 1, 2, 3, 2, 1, 0, 1, 2}},
        {"run", AnimLoop::Once, {0, 1, 2, 3, 2, 1, 0}},
        {"back", AnimLoop::Default, {2, 1, 0, 2, 1, 0}},
        {"ppr", AnimLoop::Default, {2, 1, 0, 1, 2, 1, 0}},
        {"hit", AnimLoop::Default, {0, 1}},
    };
    for (const Case& c : cases) {
        const int clip = set.FindClip(c.name);
        if (clip < 0) {
            reason = std::string("고정 데이터에 태그 ") + c.name + " 가 없다";
            return false;
        }
        std::vector<int> expected;
        for (int p : c.clipOrder) {
            expected.push_back(set.clips[static_cast<size_t>(clip)].from + p);
        }
        const std::vector<int> actual = ShownOrder(set, c.name, c.loop, expected.size() + 1);
        const bool finite = c.loop != AnimLoop::Default || set.clips[static_cast<size_t>(clip)].repeat != 0;
        const std::vector<int> head(actual.begin(), actual.begin() + static_cast<long>(std::min(actual.size(), expected.size())));
        if (head != expected || (finite && actual.size() != expected.size())) {
            std::string got;
            for (int f : actual) {
                got += std::to_string(f) + " ";
            }
            reason = std::string(c.name) + " 순서가 다르다: " + got;
            return false;
        }
    }
    return true;
}

int TicksFor(int durationMs) { return (durationMs * framework::kTickRate + 999) / 1000; }

bool RunPlayControlTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadFixture(set, json, reason)) {
        return false;
    }
    const AnimClip& idle = set.clips[static_cast<size_t>(set.FindClip("idle"))];
    const int firstTicks = TicksFor(set.frames[static_cast<size_t>(idle.from)].durationMs);
    SpriteAnimator anim(&set);
    if (anim.Play("없는 태그") || anim.Frame() != -1 || !anim.Current().empty()) {
        reason = "모르는 이름이 상태를 바꿨다";
        return false;
    }
    // 시작 틱은 시간을 더하지 않으므로 첫 프레임은 Step firstTicks 번 동안 보이고 그다음 Step 에서 넘어간다
    anim.Play("idle");
    for (int t = 0; t < firstTicks; ++t) {
        anim.Step();
    }
    // 같은 태그를 다시 부르면 그대로 이어진다
    anim.Play("idle");
    if (anim.Frame() != idle.from) {
        reason = "첫 프레임이 제 길이보다 일찍 넘어갔다";
        return false;
    }
    anim.Step();
    if (anim.Frame() != idle.from + 1 || !anim.FrameChanged()) {
        reason = "같은 태그 Play 가 위치를 되돌렸거나 첫 프레임 길이가 틀렸다";
        return false;
    }
    anim.Play("idle", {AnimLoop::Default, 1.0f, true});
    if (anim.Frame() != idle.from) {
        reason = "restart 가 처음으로 돌아가지 않았다";
        return false;
    }
    anim.Pause();
    for (int t = 0; t < 100; ++t) {
        anim.Step();
    }
    if (anim.Frame() != idle.from || anim.IsPlaying()) {
        reason = "Pause 중에 진행했다";
        return false;
    }
    anim.Play("idle");
    for (int t = 0; t <= firstTicks; ++t) {
        anim.Step();
    }
    if (anim.Frame() != idle.from + 1) {
        reason = "Pause 뒤 Play 가 이어서 돌지 않았다";
        return false;
    }
    anim.Stop();
    if (anim.Frame() != idle.from || anim.IsPlaying() || anim.Current() != "idle") {
        reason = "Stop 이 첫 프레임으로 돌아가 멈추지 않았다";
        return false;
    }
    anim.SetSpeed(0.0f);
    anim.Play("idle");
    for (int t = 0; t < 1000; ++t) {
        anim.Step();
    }
    if (anim.Frame() != idle.from || !anim.IsPlaying()) {
        reason = "배속 0 에서 진행했다";
        return false;
    }

    // 끝없는 태그 뒤의 대기열은 틀지 않고, 아무것도 돌지 않으면 Queue 가 바로 튼다
    SpriteAnimator looping(&set);
    looping.Play("run");
    looping.Queue("idle");
    for (int t = 0; t < 1000; ++t) {
        looping.Step();
    }
    SpriteAnimator idleStart(&set);
    if (looping.Current() != "run" || !idleStart.Queue("idle") || idleStart.Current() != "idle" || !idleStart.IsPlaying()) {
        reason = "대기열 규칙이 틀렸다";
        return false;
    }
    // 끝난 태그를 다시 Play 하면 처음부터다
    SpriteAnimator once(&set);
    once.Play("hit");
    for (int t = 0; t < 1000 && !once.IsFinished(); ++t) {
        once.Step();
    }
    const int hitFrom = set.clips[static_cast<size_t>(set.FindClip("hit"))].from;
    if (!once.IsFinished() || !once.Play("hit") || once.Frame() != hitFrom || !once.IsPlaying()) {
        reason = "끝난 태그를 다시 틀지 않았다";
        return false;
    }

    // Bind: 같은 이름 태그가 있으면 처음부터, 없으면 비운다
    SpriteAnimSet reordered = set;
    std::reverse(reordered.clips.begin(), reordered.clips.end());
    SpriteAnimSet withoutRun = set;
    withoutRun.clips.erase(withoutRun.clips.begin() + set.FindClip("run"));
    SpriteAnimator bound(&set);
    bound.Play("run");
    for (int t = 0; t < 40; ++t) {
        bound.Step();
    }
    bound.Bind(&reordered);
    if (bound.Current() != "run" || bound.Frame() != set.clips[static_cast<size_t>(set.FindClip("run"))].from) {
        reason = "Bind 가 같은 이름 태그를 처음부터 틀지 않았다";
        return false;
    }
    bound.Bind(&withoutRun);
    if (!bound.Current().empty() || bound.Frame() != -1 || bound.IsPlaying()) {
        reason = "Bind 가 없는 태그를 비우지 않았다";
        return false;
    }
    return true;
}

bool RunPlayInPhaseTest(std::string& reason) {
    // PlayInPhase 는 프레임 수·방향이 같은 다른 태그로 바꿀 때 태그 안 위치와 프레임 안 경과를 잇는다: 한 태그만 돈 재생기와 틱마다 같은
    // ClipFrame 이고 같은 틱에 넘어간다. 지금 프레임에 다시 들어서지 않는다. 프레임 수·방향이 다르거나 끝난 태그, 같은 태그는 Play 와 같다
    SpriteAnimSet set;
    const int lengths[] = {50, 117, 83, 33};  // 틱 길이로 나누어떨어지지 않는 길이를 섞는다(자리 잡기 값)
    for (int k = 0; k < 4; ++k) {
        for (const int ms : lengths) {
            set.frames.push_back({{0, 0, 1, 1}, 0, 0, ms, uint64_t{1} << k});
        }
    }
    set.clips = {{"a", 0, 3}, {"b", 4, 7}, {"short", 8, 10}, {"rev", 12, 15, AnimDirection::Reverse}, {"pp", 8, 11, AnimDirection::PingPong}};
    SpriteAnimator ref(&set);
    SpriteAnimator anim(&set);
    ref.Play("a");
    anim.Play("a");
    // 바꿀 때마다 같은 틱의 ref 와 맞춰 본다. 바꾸는 틱은 프레임 한가운데가 되도록 엇갈린 간격으로 고른다(자리 잡기 값)
    const char* order[] = {"b", "a", "b"};
    int tick = 0;
    for (const char* name : order) {
        for (int t = 0; t < 7; ++t, ++tick) {
            ref.Step();
            anim.Step();
        }
        if (!anim.PlayInPhase(name) || anim.Current() != name || anim.ClipFrame() != ref.ClipFrame()) {
            reason = std::string(name) + " 로 바꾼 틱에 위치가 이어지지 않았다";
            return false;
        }
        for (int t = 0; t < 40; ++t, ++tick) {
            ref.Step();
            anim.Step();
            if (anim.Current() != name || anim.ClipFrame() != ref.ClipFrame() || anim.FrameChanged() != ref.FrameChanged()) {
                reason = std::string(name) + " 로 바꾼 뒤 틱 " + std::to_string(tick) + " 에 ClipFrame " + std::to_string(anim.ClipFrame()) +
                         " (기대 " + std::to_string(ref.ClipFrame()) + ")";
                return false;
            }
            // 이벤트 비트는 태그마다 다르므로 들어선 프레임이 있을 때만 그 태그의 비트가 든다
            const uint64_t bit = uint64_t{1} << (name[0] == 'a' ? 0 : 1);
            if (anim.EnteredEvents() != (ref.FrameChanged() ? bit : 0)) {
                reason = std::string(name) + " 로 바꾼 뒤 틱 " + std::to_string(tick) + " 의 들어선 이벤트가 틀렸다";
                return false;
            }
        }
    }
    // 바꾼 틱 다음 Step 에서 넘어가지 않으면 들어선 이벤트가 없다(지금 프레임에 다시 들어서지 않는다)
    anim.PlayInPhase("a");
    ref.Step();
    anim.Step();
    if (!ref.FrameChanged() && anim.EnteredEvents() != 0) {
        reason = "위상을 이어 바꾼 프레임에 다시 들어섰다";
        return false;
    }
    // 프레임 수·방향이 다르면 처음부터, 같은 태그는 그대로, 모르는 이름은 바꾸지 않는다
    struct Case {
        const char* name;
        int frame;  // 바꾼 직후 기대 세트 프레임
    };
    for (const Case& c : {Case{"short", 8}, Case{"rev", 15}, Case{"pp", 8}}) {
        SpriteAnimator x(&set);
        x.Play("a");
        for (int t = 0; t < 7; ++t) {
            x.Step();
        }
        if (!x.PlayInPhase(c.name) || x.Current() != c.name || x.Frame() != c.frame) {
            reason = std::string(c.name) + " 는 처음부터 틀어야 한다: 프레임 " + std::to_string(x.Frame());
            return false;
        }
    }
    {
        SpriteAnimator x(&set);
        x.Play("a");
        for (int t = 0; t < 7; ++t) {
            x.Step();
        }
        const int frame = x.Frame();
        if (!x.PlayInPhase("a") || x.Frame() != frame || x.PlayInPhase("없는 태그") || x.Current() != "a" || x.Frame() != frame) {
            reason = "같은 태그나 모르는 이름이 위치를 바꿨다";
            return false;
        }
        // 끝난 태그에서는 처음부터 튼다
        x.Play("a", {AnimLoop::Once, 1.0f, true});
        for (int t = 0; t < 1000 && !x.IsFinished(); ++t) {
            x.Step();
        }
        if (!x.IsFinished() || !x.PlayInPhase("b") || x.Frame() != 4 || !x.IsPlaying()) {
            reason = "끝난 태그에서 바꾼 태그가 처음부터 돌지 않았다";
            return false;
        }
    }
    return true;
}

bool RunFrameDestTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadFixture(set, json, reason)) {
        return false;
    }
    const int x = 100;
    const int y = 50;
    for (int i = 0; i < static_cast<int>(set.frames.size()); ++i) {
        const framework::AnimFrame& f = set.frames[static_cast<size_t>(i)];
        const AnimRect plain = framework::AnimFrameDest(set, i, x, y, false, false);
        // 피벗이 (x, y) 에 오면 캔버스 왼쪽 위는 (x - pivot) 이고 그림은 캔버스 안 오프셋 자리다
        if (plain.x != x - set.pivotX + f.offsetX || plain.y != y - set.pivotY + f.offsetY || plain.w != f.src.w ||
            plain.h != f.src.h) {
            reason = "뒤집지 않은 자리가 틀렸다";
            return false;
        }
        // 뒤집으면 피벗을 지나는 축에 비친다: 축에서 왼쪽 끝까지와 반대쪽 끝까지 거리가 같다
        const AnimRect fx = framework::AnimFrameDest(set, i, x, y, true, false);
        const AnimRect fy = framework::AnimFrameDest(set, i, x, y, false, true);
        if (x - plain.x != fx.x + fx.w - x || fx.y != plain.y || y - plain.y != fy.y + fy.h - y || fy.x != plain.x) {
            reason = "뒤집은 자리가 피벗 축에 비치지 않는다";
            return false;
        }
    }
    const AnimRect none = framework::AnimFrameDest(set, static_cast<int>(set.frames.size()), x, y, false, false);
    if (none.w != 0 || none.h != 0 || framework::AnimFrameDest(set, -1, x, y, false, false).w != 0) {
        reason = "범위 밖 프레임이 크기 0 이 아니다";
        return false;
    }
    return true;
}

bool LoadEventsFixture(SpriteAnimSet& set, std::string& json, std::string& reason) {
    json = ReadAll(fs::path(LOOM_TESTS_DIR) / "SpriteAnim" / "events.json");
    if (json.empty()) {
        reason = "Tests/SpriteAnim/events.json 을 읽지 못했다";
        return false;
    }
    std::string error;
    if (!framework::ParseAsepriteSheet(json, set, error)) {
        reason = "이벤트 고정 데이터를 읽지 못했다: " + error;
        return false;
    }
    return true;
}

// 참조 구현: 공백·쉼표로 나눈 비지 않은 낱말
std::vector<std::string> Words(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',') {
            if (!word.empty()) {
                words.push_back(word);
            }
            word.clear();
        } else {
            word += c;
        }
    }
    if (!word.empty()) {
        words.push_back(word);
    }
    return words;
}

// Aseprite 가 내보낸 이벤트·상자 고정 데이터를 원래 JSON 에서 다시 만든 값과 맞춘다
bool RunEventsFixtureTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadEventsFixture(set, json, reason)) {
        return false;
    }
    JsonValue root;
    std::string error;
    if (!loom::ParseJson(json, root, error)) {
        reason = error;
        return false;
    }
    const JsonValue& meta = *root.Find("meta");
    std::vector<std::string> names;
    std::vector<uint64_t> expected(set.frames.size(), 0);
    for (const JsonValue& layer : meta.Find("layers")->Items()) {
        const JsonValue* cels = layer.Find("cels");
        if (cels == nullptr) {
            continue;
        }
        for (const JsonValue& cel : cels->Items()) {
            const JsonValue* data = cel.Find("data");
            for (const std::string& w : Words(data == nullptr ? "" : data->AsString())) {
                auto it = std::find(names.begin(), names.end(), w);
                if (it == names.end()) {
                    it = names.insert(names.end(), w);
                }
                expected[static_cast<size_t>(RawInt(cel, "frame"))] |= uint64_t{1} << (it - names.begin());
            }
        }
    }
    if (set.events != names) {
        reason = "이벤트 이름·순서가 원래 JSON 의 셀 데이터와 다르다";
        return false;
    }
    for (size_t f = 0; f < set.frames.size(); ++f) {
        if (set.frames[f].events != expected[f]) {
            reason = "프레임 " + std::to_string(f) + " 의 이벤트가 원래 JSON 과 다르다";
            return false;
        }
    }
    size_t boxes = 0;
    for (const JsonValue& slice : meta.Find("slices")->Items()) {
        const std::string& name = slice.Find("name")->AsString();
        if (name == framework::kPivotSliceName) {
            continue;
        }
        ++boxes;
        const int box = set.FindBox(name);
        const JsonValue& keys = *slice.Find("keys");
        if (box < 0 || keys.Items().size() != 1) {
            reason = "상자 " + name + " 이 없거나 고정 데이터의 키가 하나가 아니다";
            return false;
        }
        const JsonValue& bounds = *keys.Items()[0].Find("bounds");
        const framework::AnimBox& b = set.boxes[static_cast<size_t>(box)];
        for (const AnimRect& r : b.frames) {
            if (r.x != RawInt(bounds, "x") || r.y != RawInt(bounds, "y") || r.w != RawInt(bounds, "w") || r.h != RawInt(bounds, "h")) {
                reason = "상자 " + name + " 의 사각형이 키 bounds 와 다르다";
                return false;
            }
        }
        if (b.frames.size() != set.frames.size() || b.event != set.FindEvent(name)) {
            reason = "상자 " + name + " 의 프레임 수나 이벤트 번호가 틀렸다";
            return false;
        }
    }
    if (boxes != set.boxes.size()) {
        reason = "상자 수가 피벗 밖 슬라이스 수와 다르다";
        return false;
    }
    // 고정 데이터는 이벤트가 이어진 상자와 아닌 상자, 틱보다 짧은 프레임에만 있는 이벤트를 담아야 아래 테스트가 의미가 있다
    bool linked = false;
    bool unlinked = false;
    for (const framework::AnimBox& b : set.boxes) {
        (b.event >= 0 ? linked : unlinked) = true;
    }
    bool shortOnly = false;
    for (size_t e = 0; e < set.events.size(); ++e) {
        bool any = false;
        bool allShort = true;
        for (const framework::AnimFrame& f : set.frames) {
            if ((f.events >> e) & 1) {
                any = true;
                allShort = allShort && f.durationMs * framework::kTickRate < 1000;
            }
        }
        shortOnly = shortOnly || (any && allShort);
    }
    if (!linked || !unlinked || !shortOnly) {
        reason = "고정 데이터가 상자·짧은 프레임 이벤트 경우를 다 담지 않는다";
        return false;
    }
    return true;
}

// 재생기의 들어선 이벤트·지금 프레임 이벤트를 참조 모델과 맞추고, 그려지지 않고 지나간 프레임의 이벤트·멈춤 뒤 이어 틀기를 본다
bool RunAnimEventsTest(std::string& reason) {
    SpriteAnimSet set;
    std::string json;
    if (!LoadEventsFixture(set, json, reason)) {
        return false;
    }
    const AnimLoop loops[] = {AnimLoop::Default, AnimLoop::Loop, AnimLoop::Once};
    const float speeds[] = {1.0f, 0.5f, 3.0f};
    for (const AnimClip& c : set.clips) {
        for (float speed : speeds) {
            for (AnimLoop loop : loops) {
                if (!CheckAgainstModel(set, c.name, loop, "", speed, 200, reason)) {
                    return false;
                }
            }
            for (const AnimClip& queued : set.clips) {
                if (!CheckAgainstModel(set, c.name, AnimLoop::Once, queued.name, speed, 200, reason)) {
                    return false;
                }
            }
        }
    }
    // 틱보다 짧은 프레임에만 있는 이벤트는 그 프레임이 그려지지 않아도 지나간 Step 에서 들어선 것으로 나온다
    int shortEvent = -1;
    for (size_t e = 0; e < set.events.size() && shortEvent < 0; ++e) {
        bool allShort = true;
        for (const framework::AnimFrame& f : set.frames) {
            allShort = allShort && (((f.events >> e) & 1) == 0 || f.durationMs * framework::kTickRate < 1000);
        }
        shortEvent = allShort ? static_cast<int>(e) : -1;
    }
    SpriteAnimator anim(&set);
    anim.Play(set.clips[0].name, {AnimLoop::Once, 1.0f, false});
    bool enteredUnseen = false;
    for (int t = 0; t < 200 && anim.IsPlaying(); ++t) {
        anim.Step();
        enteredUnseen = enteredUnseen || (anim.JustEntered(shortEvent) && !anim.HasEvent(shortEvent));
    }
    if (!enteredUnseen) {
        reason = "그려지지 않고 지나간 프레임의 이벤트가 들어선 이벤트에 없다";
        return false;
    }
    if (anim.HasEvent(-1) || anim.JustEntered(-1) || anim.HasEvent(framework::kMaxAnimEvents) ||
        anim.JustEntered(framework::kMaxAnimEvents)) {
        reason = "범위 밖 이벤트 번호가 참이다";
        return false;
    }
    // 멈춘 뒤 이어서 틀면 지금 프레임에 다시 들어서지 않는다. Stop 뒤 Play 는 첫 프레임에 다시 들어선다
    const AnimClip& first = set.clips[0];
    const uint64_t firstEvents = set.frames[static_cast<size_t>(first.from)].events;
    SpriteAnimator paused(&set);
    paused.Play(first.name);
    paused.Step();
    paused.Pause();
    paused.Play(first.name);
    paused.Step();
    const uint64_t resumed = paused.EnteredEvents();
    paused.Stop();
    paused.Play(first.name);
    paused.Step();
    if (firstEvents == 0 || resumed != 0 || paused.EnteredEvents() != firstEvents) {
        reason = "멈춤 뒤 이어 틀기나 Stop 뒤 다시 틀기의 들어선 이벤트가 틀렸다";
        return false;
    }
    return true;
}

// 프레임마다 다른 슬라이스 키와 크기 0 키를 담은 세 프레임 시트. 셀 데이터로 세 프레임 모두에 hit, 둘째·셋째에 multi 이벤트가 있다
constexpr std::string_view kBoxSheet = R"({"frames":[
 {"frame":{"x":0,"y":0,"w":4,"h":4},"spriteSourceSize":{"x":0,"y":0,"w":4,"h":4},"sourceSize":{"w":4,"h":4},"duration":100},
 {"frame":{"x":4,"y":0,"w":4,"h":4},"spriteSourceSize":{"x":0,"y":0,"w":4,"h":4},"sourceSize":{"w":4,"h":4},"duration":100},
 {"frame":{"x":8,"y":0,"w":4,"h":4},"spriteSourceSize":{"x":0,"y":0,"w":4,"h":4},"sourceSize":{"w":4,"h":4},"duration":100}],
 "meta":{"size":{"w":12,"h":4},
  "layers":[{"name":"a","cels":[{"frame":0,"data":"hit"},{"frame":1,"data":"hit multi"},{"frame":2,"data":"hit,multi"}]}],
  "slices":[
   {"name":"pivot","keys":[{"frame":0,"bounds":{"x":0,"y":0,"w":4,"h":4},"pivot":{"x":2,"y":4}}]},
   {"name":"hit","keys":[{"frame":1,"bounds":{"x":1,"y":0,"w":5,"h":2}},{"frame":2,"bounds":{"x":0,"y":0,"w":0,"h":0}}]},
   {"name":"multi","keys":[{"frame":0,"bounds":{"x":0,"y":1,"w":1,"h":1}},{"frame":2,"bounds":{"x":3,"y":2,"w":2,"h":3}}]}]}})";

bool RunBoxesTest(std::string& reason) {
    // Aseprite 고정 데이터: 상자는 이름이 같은 이벤트가 있는 프레임에서만 켜지고, 피벗 기준 사각형이며 뒤집으면 피벗 축에 비친다
    SpriteAnimSet set;
    std::string json;
    if (!LoadEventsFixture(set, json, reason)) {
        return false;
    }
    for (int box = 0; box < static_cast<int>(set.boxes.size()); ++box) {
        const framework::AnimBox& b = set.boxes[static_cast<size_t>(box)];
        for (int f = 0; f < static_cast<int>(set.frames.size()); ++f) {
            const bool on = b.event >= 0 && ((set.frames[static_cast<size_t>(f)].events >> b.event) & 1) != 0;
            AnimRect plain{-99, -99, -99, -99};
            AnimRect fx;
            AnimRect fy;
            const bool got = framework::AnimBoxAt(set, box, f, false, false, plain);
            if (got != on || framework::AnimBoxAt(set, box, f, true, false, fx) != on ||
                framework::AnimBoxAt(set, box, f, false, true, fy) != on) {
                reason = "상자 " + b.name + " 프레임 " + std::to_string(f) + " 켜짐이 이름이 같은 이벤트와 다르다";
                return false;
            }
            if (!on) {
                if (plain.x != -99 || plain.w != -99) {
                    reason = "꺼진 상자가 out 을 바꿨다";
                    return false;
                }
                continue;
            }
            const AnimRect& r = b.frames[static_cast<size_t>(f)];
            if (plain.x != r.x - set.pivotX || plain.y != r.y - set.pivotY || plain.w != r.w || plain.h != r.h ||
                -plain.x != fx.x + fx.w || fx.y != plain.y || -plain.y != fy.y + fy.h || fy.x != plain.x) {
                reason = "상자 " + b.name + " 의 피벗 기준 자리나 뒤집은 자리가 틀렸다";
                return false;
            }
        }
    }
    AnimRect untouched;
    if (framework::AnimBoxAt(set, -1, 0, false, false, untouched) ||
        framework::AnimBoxAt(set, static_cast<int>(set.boxes.size()), 0, false, false, untouched) ||
        framework::AnimBoxAt(set, 0, static_cast<int>(set.frames.size()), false, false, untouched)) {
        reason = "범위 밖 상자·프레임이 참이다";
        return false;
    }

    // 프레임마다 다른 키: 첫 키 앞 프레임은 첫 키, 키는 다음 키 앞까지, 크기 0 키는 상자를 없앤다
    SpriteAnimSet keyed;
    std::string error;
    if (!framework::ParseAsepriteSheet(kBoxSheet, keyed, error)) {
        reason = "키 시트를 읽지 못했다: " + error;
        return false;
    }
    const int hit = keyed.FindBox("hit");
    const int multi = keyed.FindBox("multi");
    AnimRect r0;
    AnimRect r1;
    AnimRect r2;
    if (hit < 0 || multi < 0 || !framework::AnimBoxAt(keyed, hit, 0, false, false, r0) ||
        !framework::AnimBoxAt(keyed, hit, 1, false, false, r1) || framework::AnimBoxAt(keyed, hit, 2, false, false, r2) ||
        r0.x != r1.x || r0.w != r1.w || r1.x != 1 - keyed.pivotX || r1.w != 5) {
        reason = "hit 상자의 첫 키 앞 프레임이나 크기 0 키 처리가 틀렸다";
        return false;
    }
    if (framework::AnimBoxAt(keyed, multi, 0, false, false, r0) || !framework::AnimBoxAt(keyed, multi, 1, false, false, r1) ||
        !framework::AnimBoxAt(keyed, multi, 2, false, false, r2) || r1.y != 1 - keyed.pivotY || r1.w != 1 ||
        r2.x != 3 - keyed.pivotX || r2.h != 3) {
        reason = "multi 상자가 이벤트 없는 프레임에서 켜졌거나 키가 다음 키 앞까지 이어지지 않았다";
        return false;
    }
    return true;
}

}  // namespace

void RunSpriteAnimTests(int& passed, int& failed) {
    RunTest("SpriteAnim/fixture_matches_raw", RunFixtureMatchesRawTest, passed, failed);
    RunTest("SpriteAnim/array_format", RunArrayFormatTest, passed, failed);
    RunTest("SpriteAnim/errors", RunErrorsTest, passed, failed);
    RunTest("SpriteAnim/sequence_model", RunSequenceModelTest, passed, failed);
    RunTest("SpriteAnim/aseprite_order", RunAsepriteOrderTest, passed, failed);
    RunTest("SpriteAnim/play_control", RunPlayControlTest, passed, failed);
    RunTest("SpriteAnim/play_in_phase", RunPlayInPhaseTest, passed, failed);
    RunTest("SpriteAnim/frame_dest", RunFrameDestTest, passed, failed);
    RunTest("SpriteAnim/events_fixture", RunEventsFixtureTest, passed, failed);
    RunTest("SpriteAnim/anim_events", RunAnimEventsTest, passed, failed);
    RunTest("SpriteAnim/boxes", RunBoxesTest, passed, failed);
}
