// 2계층 프레임워크 헤드리스 테스트. loom::ObjectTable 의 수명·조회·순회를 게임과 무관한 작은 오브젝트로 확인하고,
// loom::ScriptSlot 이 끝난 인스턴스의 번호를 다시 받은 인스턴스를 건드리지 않는지,
// loom::ChoicePrompt 의 커서 규칙과 MakeWaitChoose 대기의 답·밀려남·끊김 처리,
// framework::Profiler 의 구역 트리·호출 수·자기 시간·기다리는 구역·카운터·켜고 끄기 규칙(시간 값 자체는 보지 않는다)과
// framework::AppendSilhouette 의 실루엣 사본 규칙, framework::FitToWidth 의 글줄 줄이기 규칙, framework::HotReload 의 다시 읽기 판단,
// framework::GraphicsBaselineFailure 의 그래픽 기준 판정,
// framework::OptionsText 의 키=값 줄 규칙과 공통 옵션(GameOptions) 읽기·쓰기·마스터 볼륨 곡선, framework::OptionsMenu 의 줄·커서·값 바꾸기 규칙,
// framework::FxPulse 의 센 쪽 우선·선형 감쇠와 framework::ScreenShake 의 결정적 오프셋 규칙,
// 월드 좌표 규약 도우미(Framework/WorldSpace.h)의 반올림·칸 번호·틱 변환,
// 화면 터치 스틱과 터치 탭 모드(framework::TouchTaps, InputState 의 탭 누적) 규칙,
// 바인딩 표(framework::InputBindings)대로 키보드·마우스·패드를 읽는 framework::ReadBindings 를 확인한다

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Embed/ChoicePrompt.h"
#include "Framework/GraphicsBaseline.h"
#include "Framework/HitShapes.h"
#include "Framework/HotReload.h"
#include "Framework/Input.h"
#include "Framework/InputBindings.h"
#include "Loom/Embed/ObjectTable.h"
#include "Framework/Options.h"
#include "Framework/OptionsMenu.h"
#include "Framework/ScreenFx.h"
#include "Loom/Embed/ScriptSlot.h"
#include "Framework/Profiler.h"
#include "Framework/Silhouette.h"
#include "Framework/SpriteGlow.h"
#include "Framework/TextFit.h"
#include "Framework/TouchStick.h"
#include "Framework/TouchTaps.h"
#include "Framework/WorldSpace.h"
#include "InputTestSupport.h"
#include "Loom/ScriptRuntime.h"
#include "TestSupport.h"

namespace {

// 테이블 계약은 instance 하나다. 나머지 필드는 게임이 정한다
struct Mob {
    int instance = -1;
    float x = 0.0f;
    float y = 0.0f;
    int hp = 1;
};

struct InstanceOnly {
    int instance = -1;
};
struct NoInstance {
    float x = 0.0f;
};
struct WrongInstanceType {
    long long instance = -1;
};
static_assert(loom::TableObject<Mob>);
static_assert(loom::TableObject<InstanceOnly>);
static_assert(!loom::TableObject<NoInstance>);
static_assert(!loom::TableObject<WrongInstanceType>);

// Probe 는 테이블에 넣어 띄우면 자기를 찾고, 테이블 밖에서 띄우면 못 찾는다(BindSelf 기본값, 속성 오류)
constexpr const char* kMobSource = R"(
script Mob {
    initial state Patrol {
        exit { ReportX(); }
    }
}
script Probe {
    initial state Run {
        enter {
            NoteTracked(IsTracked());
            NoteHp(self.Hp);
        }
    }
}
)";

// 스크립트 런타임과 Mob 테이블 하나. 호스트 함수는 바인딩 도우미로 건다
struct MobWorld {
    loom::ScriptRuntime runtime;
    loom::ObjectTable<Mob> mobs;
    std::vector<double> reports;
    std::vector<bool> tracked;
    std::vector<int64_t> hps;

    bool Init(std::string& reason) {
        loom::Host& host = runtime.Host();
        // exit 의 ReportX 는 HostSelf 번호로 지워지는 중인 자기를 찾아 x 를 남긴다
        loom::BindSelf(host, "ReportX", mobs, [this](const Mob& mob) { reports.push_back(mob.x); });
        loom::BindSelf(host, "IsTracked", mobs, [](const Mob&) -> bool { return true; });
        loom::BindObjectProperty(runtime, "Hp", mobs, [](const Mob& mob) -> int64_t { return mob.hp; });
        host.Bind("NoteTracked", [this](bool v) { tracked.push_back(v); });
        host.Bind("NoteHp", [this](int64_t v) { hps.push_back(v); });
        // 도우미로 건 함수의 등록 자리는 도우미 안(ObjectTable.h)이 아니라 도우미를 부른 이 파일이다
        const std::string here = std::source_location::current().file_name();
        if (host.Find("ReportX")->source != here || host.FindObjectMember("Hp")->source != here) {
            reason = "바인딩 도우미의 등록 자리가 부른 파일이 아니다: " + host.Find("ReportX")->source;
            return false;
        }
        std::string err;
        if (!runtime.LoadSource(kMobSource, err)) {
            reason = "스크립트 로드 실패: " + err;
            return false;
        }
        return true;
    }

    int Spawn(float x) {
        Mob mob;
        mob.x = x;
        return mobs.Spawn(*runtime.Scheduler(), "Mob", {}, mob);
    }
};

std::vector<float> LiveXs(const loom::ObjectTable<Mob>& table) {
    std::vector<float> xs;
    for (const Mob& m : table) {
        xs.push_back(m.x);
    }
    return xs;
}

bool RunObjectTableSpawnFindDespawnTest(std::string& reason) {
    MobWorld w;
    if (!w.Init(reason)) {
        return false;
    }
    const float xs[] = {1.0f, 5.0f, 30.0f};
    for (int i = 0; i < 3; ++i) {
        if (w.Spawn(xs[i]) != i) {
            reason = "Spawn 인덱스가 넣은 순서가 아니다";
            return false;
        }
    }
    w.runtime.Tick();
    const loom::Scheduler& sched = *w.runtime.Scheduler();
    for (size_t i = 0; i < 3; ++i) {
        const Mob* m = w.mobs.Find(sched, w.mobs.HandleOf(sched, i));
        if (!m || m->x != xs[i]) {
            reason = "핸들로 찾지 못했다";
            return false;
        }
    }
    // exit 의 HostSelf 동사는 지워지는 중인 자기를 찾는다(번호 대응을 Despawn 뒤에 지운다)
    const int removed = w.mobs[2].instance;
    w.mobs.Despawn(w.runtime.Scheduler(), 2);
    if (w.reports != std::vector<double>{30.0}) {
        reason = "exit 에서 자기를 찾지 못했다";
        return false;
    }
    if (w.mobs.Find(removed) || w.mobs.IsLive(2) || w.mobs.Size() != 3) {
        reason = "Despawn 뒤 칸 상태가 다르다";
        return false;
    }
    if (LiveXs(w.mobs) != std::vector<float>{1.0f, 5.0f}) {
        reason = "Despawn 뒤 순회가 빈 칸을 건너뛰지 않는다";
        return false;
    }
    return true;
}

bool RunObjectTableDetachScriptTest(std::string& reason) {
    MobWorld w;
    if (!w.Init(reason)) {
        return false;
    }
    w.Spawn(1.0f);
    w.Spawn(2.0f);
    w.runtime.Tick();
    // 시체처럼 오브젝트는 남기고 스크립트만 없앤다
    const int detached = w.mobs[0].instance;
    w.mobs.DetachScript(w.runtime.Scheduler(), 0);
    w.runtime.Tick();  // 비운 인스턴스 칸을 스케줄러가 걷어 내 다음 스폰이 그 번호를 다시 쓸 수 있게 한다
    if (!w.mobs.IsLive(0) || w.mobs[0].instance != -1 || LiveXs(w.mobs) != std::vector<float>{1.0f, 2.0f}) {
        reason = "DetachScript 뒤 오브젝트가 남지 않았다";
        return false;
    }
    // 새로 띄운 오브젝트가 옛 번호를 받아도 시체와 엮이지 않는다. 방을 비울 때 새 인스턴스만 한 번 Despawn 된다
    const int fresh = w.Spawn(3.0f);
    if (w.mobs[static_cast<size_t>(fresh)].instance != detached) {
        reason = "스케줄러가 비운 번호를 다시 쓰지 않아 이 검사가 엮임을 재현하지 못한다";
        return false;
    }
    const Mob* found = w.mobs.Find(w.mobs[static_cast<size_t>(fresh)].instance);
    if (!found || found->x != 3.0f) {
        reason = "새 인스턴스를 찾지 못했다";
        return false;
    }
    w.reports.clear();
    w.mobs.DespawnAll(w.runtime.Scheduler());
    if (w.mobs.Size() != 0 || w.reports != std::vector<double>{2.0, 3.0}) {
        reason = "DespawnAll 이 시체를 건드렸거나 산 인스턴스를 빠뜨렸다";
        return false;
    }
    return true;
}

bool RunObjectTableIterationAndCompactTest(std::string& reason) {
    MobWorld w;
    if (!w.Init(reason)) {
        return false;
    }
    w.Spawn(1.0f);
    w.Spawn(2.0f);
    w.Spawn(3.0f);
    w.mobs.Despawn(w.runtime.Scheduler(), 0);

    // 도는 중에 새로 넣어도 지금 원소 참조가 살아 있고, 새 원소는 이번 순회에서 돌지 않는다
    int visited = 0;
    for (Mob& m : w.mobs) {
        visited++;
        if (m.x == 2.0f) {
            w.Spawn(9.0f);
            m.x = 2.5f;
        }
    }
    if (visited != 2 || w.mobs[1].x != 2.5f) {
        reason = "순회 중 스폰을 견디지 못했다";
        return false;
    }
    // 압축하면 빈 칸이 빠지고 넣은 순서가 유지되며 번호 대응이 새 인덱스를 가리킨다
    w.mobs.Compact();
    if (w.mobs.Size() != 3 || LiveXs(w.mobs) != std::vector<float>{2.5f, 3.0f, 9.0f}) {
        reason = "Compact 순서가 다르다";
        return false;
    }
    for (size_t i = 0; i < w.mobs.Size(); ++i) {
        if (w.mobs.IndexOf(w.mobs[i].instance) != static_cast<int>(i)) {
            reason = "Compact 뒤 번호 대응이 어긋났다";
            return false;
        }
    }
    return true;
}

bool RunObjectTableReloadClearTest(std::string& reason) {
    MobWorld w;
    if (!w.Init(reason)) {
        return false;
    }
    w.Spawn(4.0f);
    w.runtime.Tick();
    std::string err;
    if (!w.runtime.LoadSource(kMobSource, err)) {
        reason = "다시 불러오기 실패: " + err;
        return false;
    }
    // 새 스케줄러는 번호를 처음부터 매긴다. Clear 로 옛 대응을 버려야 새 번호가 옛 오브젝트에 엮이지 않는다
    w.mobs.Clear();
    w.Spawn(7.0f);
    const Mob* m = w.mobs.Find(w.mobs[0].instance);
    if (w.mobs.Size() != 1 || !m || m->x != 7.0f) {
        reason = "다시 불러온 뒤 조회가 틀렸다";
        return false;
    }
    return true;
}

bool RunObjectTableBindHelpersTest(std::string& reason) {
    MobWorld w;
    if (!w.Init(reason)) {
        return false;
    }
    Mob mob;
    mob.hp = 7;
    w.mobs.Spawn(*w.runtime.Scheduler(), "Probe", {}, mob);
    // 테이블 밖에서 띄운 같은 스크립트. BindSelf 는 fn 을 부르지 않고 false, 속성은 런타임 오류다
    if (w.runtime.Scheduler()->SpawnScript("Probe") < 0) {
        reason = "테이블 밖 Probe 를 띄우지 못했다";
        return false;
    }
    w.runtime.Tick();
    if (w.tracked != std::vector<bool>{true, false}) {
        reason = "BindSelf 가 테이블 안팎을 가르지 못했다";
        return false;
    }
    if (w.hps != std::vector<int64_t>{7}) {
        reason = "BindObjectProperty 값이 다르다";
        return false;
    }
    const auto& errors = w.runtime.RuntimeErrors();
    if (errors.size() != 1 || errors[0].message.find("Hp") == std::string::npos) {
        reason = "테이블에 없는 핸들의 속성이 런타임 오류가 아니다";
        return false;
    }
    return true;
}

bool RunObjectTableReentryTest(std::string& reason) {
    struct Obj {
        int instance = -1;
        int tag = 42;
    };
    loom::ScriptRuntime runtime;
    loom::ObjectTable<Obj> table;
    bool foundInExit = false;
    loom::BindSelf(runtime.Host(), "CheckSelfInExit", table, [&](Obj& o) {
        foundInExit = (o.tag == 42);
        table.Despawn(runtime.Scheduler(), table.IndexOf(o.instance));
    });
    const char* src = R"(
script S {
    initial state Run {
        exit { CheckSelfInExit(); }
    }
}
)";
    std::string err;
    if (!runtime.LoadSource(src, err, 60)) {
        reason = "재진입 Despawn 테스트 컴파일 실패: " + err;
        return false;
    }
    int idx = table.Spawn(*runtime.Scheduler(), "S", {}, Obj{});
    runtime.Tick();
    table.Despawn(runtime.Scheduler(), static_cast<size_t>(idx));
    if (!foundInExit) {
        reason = "exit 내 재진입 Despawn 시 자기 조회 실패";
        return false;
    }
    return true;
}

// ---- 스크립트 칸 ----

// ScriptSlot 은 세대 핸들로 살아 있는지를 본다. 칸이 든 인스턴스가 칸 밖에서 끝나고 그 번호를 다른 인스턴스가 다시 받아도
// 칸은 그 인스턴스에 이벤트를 보내거나 그것을 지우지 않는다
bool RunScriptSlotTest(std::string& reason) {
    loom::ScriptRuntime runtime;
    std::vector<std::string> log;
    runtime.Host().Bind("Note", [&log](std::string_view text) { log.emplace_back(text); });
    const char* src = R"(
script Skill {
    initial state Run {
        on Hit() { Note("skill"); }
    }
}
script Other {
    initial state Run {
        on Hit() { Note("other"); }
    }
}
)";
    std::string err;
    if (!runtime.LoadSource(src, err, 60)) {
        reason = "스크립트 칸 테스트 컴파일 실패: " + err;
        return false;
    }
    loom::Scheduler* sched = runtime.Scheduler();
    loom::ScriptSlot slot;
    if (!slot.Spawn(*sched, "Skill") || !slot.IsAlive(sched)) {
        reason = "칸에 스크립트를 띄우지 못했다";
        return false;
    }
    runtime.Tick();
    if (!slot.Send(sched, "Hit")) {
        reason = "살아 있는 칸에 이벤트를 보내지 못했다";
        return false;
    }
    runtime.Tick();

    // 칸 밖에서 끝난 번호를 Other 가 다시 받는다
    const int old = slot.Instance();
    sched->Despawn(old);
    runtime.Tick();
    const int other = sched->SpawnScript("Other");
    if (other != old) {
        reason = "끝난 번호를 다시 쓰지 않아 이 검사가 성립하지 않는다";
        return false;
    }
    runtime.Tick();
    if (!slot.Holds() || slot.IsAlive(sched) || slot.Send(sched, "Hit")) {
        reason = "끝난 칸이 번호를 다시 받은 인스턴스를 살아 있는 칸으로 봤다";
        return false;
    }
    slot.Despawn(sched);
    runtime.Tick();
    if (slot.Holds() || !sched->IsAlive(other)) {
        reason = "칸의 Despawn 이 번호를 다시 받은 인스턴스를 지웠다";
        return false;
    }

    // 다시 띄우면 앞 인스턴스를 지운다. Forget 은 지우지 않고 칸만 비운다
    slot.Spawn(*sched, "Skill");
    const loom::ObjectHandle first = sched->HandleOf(slot.Instance());
    slot.Spawn(*sched, "Skill");
    const loom::ObjectHandle second = sched->HandleOf(slot.Instance());
    if (sched->IsAlive(first) || !sched->IsAlive(second)) {
        reason = "다시 띄울 때 앞 인스턴스를 지우지 않았다";
        return false;
    }
    slot.Forget();
    if (slot.Holds() || !sched->IsAlive(second)) {
        reason = "Forget 이 인스턴스를 지웠거나 칸을 비우지 않았다";
        return false;
    }
    if (log != std::vector<std::string>{"skill"}) {
        reason = "이벤트가 엉뚱한 인스턴스에 갔다";
        return false;
    }
    return true;
}

// ---- 질문 칸 ----

// ChoicePrompt 는 숨긴 선택지를 건너뛰며 커서를 돌리고, MakeWaitChoose 대기는 자기 질문의 답(인자 자리)만 받고
// 다른 질문에 밀리면 -1 을 받으며, 대기가 끊기면 그 질문이 떠 있을 때만 close 를 부른다
bool RunChoicePromptTest(std::string& reason) {
    loom::ChoicePrompt prompt;
    loom::ScriptRuntime runtime;
    std::vector<int64_t> got;
    int closes = 0;
    loom::Host& host = runtime.Host();
    host.Add(loom::MakeWaitChoose(
        "WaitPick", prompt, [&prompt](std::vector<std::string> options) { return prompt.Ask(std::move(options)); },
        [&prompt, &closes]() {
            ++closes;
            prompt.Close();
        }));
    host.Bind("Got", [&got](int64_t v) { got.push_back(v); });
    const char* src = R"(
script Asker {
    initial state Run {
        enter {
            Got(WaitPick("", "B", "", "D"));
            Got(WaitPick("X", "Y"));
        }
    }
}
)";
    std::string err;
    if (!runtime.LoadSource(src, err, 60)) {
        reason = "질문 칸 테스트 컴파일 실패: " + err;
        return false;
    }
    loom::Scheduler* sched = runtime.Scheduler();
    sched->SpawnScript("Asker");
    runtime.Tick();
    if (!prompt.open || prompt.options.size() != 4 || prompt.cursor != 1) {
        reason = "질문이 뜨지 않았거나 커서가 처음 보이는 선택지가 아니다";
        return false;
    }
    // 숨긴 선택지를 건너뛰고 끝에서 반대쪽으로 돈다
    prompt.MoveCursor(1);
    const int down = prompt.cursor;
    prompt.MoveCursor(1);
    const int wrapped = prompt.cursor;
    prompt.MoveCursor(-1);
    if (down != 3 || wrapped != 1 || prompt.cursor != 3) {
        reason = std::format("커서 이동이 틀렸다 ({} {} {})", down, wrapped, prompt.cursor);
        return false;
    }
    prompt.Answer();
    runtime.Tick();
    runtime.Tick();
    if (got != std::vector<int64_t>{3} || !prompt.open || prompt.options.size() != 2) {
        reason = "답한 인자 자리를 받지 못했거나 다음 질문이 뜨지 않았다";
        return false;
    }
    // 밖에서 질문을 닫으면(다른 질문에 밀린 것과 같다) 기다리던 쪽은 -1 을 받는다
    prompt.Close();
    runtime.Tick();
    runtime.Tick();
    if (got != std::vector<int64_t>{3, -1} || closes != 0) {
        reason = "밀려난 대기가 -1 을 받지 못했다";
        return false;
    }
    // 기다리는 인스턴스가 지워지면 떠 있는 자기 질문을 닫는다
    const int second = sched->SpawnScript("Asker");
    runtime.Tick();
    const uint64_t asked = prompt.serial;
    sched->Despawn(second);
    runtime.Tick();
    if (closes != 1 || prompt.open || prompt.serial == asked) {
        reason = "끊긴 대기가 떠 있는 질문을 닫지 않았다";
        return false;
    }
    return true;
}

// ---- 프로파일러 ----

// 같은 시각 값으로 낸 합끼리 견줄 때의 허용 오차(밀리초). 나노초 정수를 실수로 나눈 반올림만 남는다
constexpr double kProfileEpsilon = 1e-6;

const framework::Profiler::ZoneStat* FindZone(const std::vector<framework::Profiler::ZoneStat>& zones, const char* name,
                                              int depth) {
    for (const framework::Profiler::ZoneStat& z : zones) {
        if (std::string(z.name) == name && z.depth == depth) {
            return &z;
        }
    }
    return nullptr;
}

bool RunProfilerToggleTest(std::string& reason) {
    // 꺼져 있으면 구역을 열지 않고, 켜기는 다음 BeginFrame 부터 적용한다. 다시 켜면 지난 기록을 지운다
    framework::Profiler prof;
    prof.BeginFrame();
    if (prof.Push("A")) {
        reason = "꺼져 있는데 구역을 열었다";
        return false;
    }
    prof.EndFrame(0.0f);
    prof.SetEnabled(true);
    if (prof.Enabled() || prof.Push("A")) {
        reason = "BeginFrame 전에 켜졌다";
        return false;
    }
    prof.BeginFrame();
    if (!prof.Enabled() || !prof.Push("A")) {
        reason = "켠 뒤 BeginFrame 에서 구역을 열지 못했다";
        return false;
    }
    prof.Pop();
    prof.EndFrame(0.0f);
    if (prof.Push("A")) {
        reason = "EndFrame 뒤에 구역을 열었다";
        return false;
    }
    if (prof.RecordedFrames() != 1) {
        reason = "기록된 프레임 수가 1 이 아니다";
        return false;
    }
    prof.SetEnabled(false);
    prof.BeginFrame();
    prof.EndFrame(0.0f);
    prof.SetEnabled(true);
    prof.BeginFrame();
    if (prof.RecordedFrames() != 0) {
        reason = "다시 켰는데 지난 기록이 남았다";
        return false;
    }
    prof.EndFrame(0.0f);
    return true;
}

bool RunProfilerTreeTest(std::string& reason) {
    // 프레임마다 A{B, B}, 기다리는 C, 그리고 다른 부모 아래의 B 를 연다
    constexpr int kFrames = 3;
    framework::Profiler prof;
    prof.SetEnabled(true);
    const std::string sameName = "B";  // 리터럴과 주소가 다른 같은 이름도 한 노드다
    for (int f = 0; f < kFrames; ++f) {
        prof.BeginFrame();
        prof.Push("A");
        prof.Push("B");
        prof.Pop();
        prof.Push(sameName.c_str());
        prof.Pop();
        prof.Pop();
        prof.Push("C", true);
        prof.Pop();
        prof.Push("B");
        prof.Pop();
        prof.EndFrame(0.016f);
    }
    const std::vector<framework::Profiler::ZoneStat> zones = prof.Zones();
    const char* order[] = {"Frame", "A", "B", "C", "B"};
    const int depths[] = {0, 1, 2, 1, 1};
    if (zones.size() != std::size(order)) {
        reason = "구역 수가 다르다: " + std::to_string(zones.size());
        return false;
    }
    for (size_t i = 0; i < zones.size(); ++i) {
        if (std::string(zones[i].name) != order[i] || zones[i].depth != depths[i]) {
            reason = "구역 순서나 깊이가 다르다: " + std::to_string(i);
            return false;
        }
    }
    const auto* a = FindZone(zones, "A", 1);
    const auto* ab = FindZone(zones, "B", 2);
    const auto* c = FindZone(zones, "C", 1);
    const auto* b = FindZone(zones, "B", 1);
    const auto* frame = FindZone(zones, "Frame", 0);
    if (a->avgCalls != 1.0 || ab->avgCalls != 2.0 || c->avgCalls != 1.0 || b->avgCalls != 1.0 || frame->avgCalls != 1.0) {
        reason = "호출 수가 다르다";
        return false;
    }
    if (!c->idle || a->idle || ab->idle) {
        reason = "기다리는 구역 표시가 다르다";
        return false;
    }
    if (std::abs(a->selfAvgMs - (a->avgMs - ab->avgMs)) > kProfileEpsilon ||
        std::abs(frame->selfAvgMs - (frame->avgMs - a->avgMs - c->avgMs - b->avgMs)) > kProfileEpsilon) {
        reason = "자기 시간이 자식을 뺀 값이 아니다";
        return false;
    }
    if (frame->selfAvgMs < -kProfileEpsilon || a->selfAvgMs < -kProfileEpsilon || a->maxMs + kProfileEpsilon < a->avgMs) {
        reason = "자기 시간이 음수이거나 최대가 평균보다 작다";
        return false;
    }
    if (std::abs(prof.AvgBusyMs() - (frame->avgMs - c->avgMs)) > kProfileEpsilon) {
        reason = "바쁜 시간이 프레임에서 기다리는 구역을 뺀 값이 아니다";
        return false;
    }
    if (std::abs(prof.AvgIntervalMs() - 16.0) > 1e-3) {
        reason = "프레임 간격 평균이 다르다";
        return false;
    }
    return true;
}

bool RunProfilerUnbalancedTest(std::string& reason) {
    // 닫지 않은 구역은 EndFrame 이 닫고, 프레임 밖의 Pop 은 아무것도 하지 않는다
    framework::Profiler prof;
    prof.SetEnabled(true);
    prof.BeginFrame();
    prof.Pop();
    prof.Push("Open");
    prof.Push("Inner");
    prof.EndFrame(0.0f);
    prof.Pop();
    prof.BeginFrame();
    prof.Push("Open");
    prof.Pop();
    prof.EndFrame(0.0f);
    const std::vector<framework::Profiler::ZoneStat> zones = prof.Zones();
    const auto* open = FindZone(zones, "Open", 1);
    const auto* inner = FindZone(zones, "Inner", 2);
    if (zones.size() != 3 || open == nullptr || inner == nullptr || open->avgCalls != 1.0 || inner->avgCalls != 0.5) {
        reason = "닫지 않은 구역 처리가 다르다";
        return false;
    }
    return true;
}

bool RunProfilerCountersHistoryTest(std::string& reason) {
    // 부르지 않은 프레임은 지난 값이 남고, 기록은 최근 kHistory 프레임만 남는다
    constexpr int64_t kFirst = 5;
    constexpr int64_t kThird = 9;
    framework::Profiler prof;
    prof.SetEnabled(true);
    prof.BeginFrame();
    prof.SetCounter("n", kFirst);
    prof.EndFrame(0.0f);
    prof.BeginFrame();
    prof.EndFrame(0.0f);
    prof.BeginFrame();
    prof.SetCounter("n", kThird);
    prof.EndFrame(0.0f);
    const std::vector<framework::Profiler::CounterStat> counters = prof.Counters();
    if (counters.size() != 1 || counters[0].max != kThird || counters[0].last != kThird ||
        std::abs(counters[0].avg - static_cast<double>(kFirst * 2 + kThird) / 3.0) > kProfileEpsilon) {
        reason = "카운터 값이 다르다";
        return false;
    }
    for (int i = 0; i < framework::Profiler::kHistory; ++i) {
        prof.BeginFrame();
        prof.EndFrame(0.0f);
    }
    if (prof.RecordedFrames() != framework::Profiler::kHistory || prof.Counters()[0].max != kThird ||
        prof.Counters()[0].avg != static_cast<double>(kThird)) {
        reason = "기록 창이 최근 프레임만 남기지 않는다";
        return false;
    }
    return true;
}

bool RunProfilerScopeTest(std::string& reason) {
    // 전역 프로파일러와 구역 매크로. 꺼져 있으면 매크로는 아무것도 열지 않는다
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetEnabled(true);
    prof.BeginFrame();
    {
        LOOM_PROFILE_SCOPE("Outer");
        LOOM_PROFILE_IDLE_SCOPE("Wait");
    }
    prof.EndFrame(0.0f);
    const std::vector<framework::Profiler::ZoneStat> zones = prof.Zones();
    const auto* wait = FindZone(zones, "Wait", 2);
    const bool ok = FindZone(zones, "Outer", 1) != nullptr && wait != nullptr && wait->idle;
    prof.SetEnabled(false);
    prof.BeginFrame();
    {
        LOOM_PROFILE_SCOPE("Ignored");
    }
    prof.EndFrame(0.0f);
    if (!ok) {
        reason = "구역 매크로가 트리를 만들지 않았다";
        return false;
    }
    if (FindZone(prof.Zones(), "Ignored", 1) != nullptr) {
        reason = "꺼진 프로파일러가 구역을 열었다";
        return false;
    }
    return true;
}

// 원본 픽셀은 그대로 두고, 뒤에 붙은 사본은 알파만 원본을 따르고(사본 알파를 곱해서) 색은 사본 색이며 알파 0 은 완전 투명이다.
// 발광 텍셀은 불투명으로 보고, 사본 알파가 발광 표시 범위에 들면 255 로 올려 사본이 빛나지 않게 한다
bool RunAppendSilhouetteTest(std::string& reason) {
    // 4x2 RGBA8. 알파가 0·불투명·반투명·발광 텍셀인 픽셀이 섞여 있다(자리 잡기 값)
    const uint8_t glow = framework::GlowAlpha(3);
    const std::vector<uint8_t> source = {
        10, 20, 30, 255, 40, 50, 60, 0,   70, 80, 90, 128, 11, 12, 13, glow,
        1,  2,  3,  0,   4,  5,  6,  255, 7,  8,  9,  1,   14, 15, 16, 200,
    };
    constexpr int kW = 4;
    constexpr int kH = 2;
    struct Case {
        uint8_t r, g, b, a;
    };
    // 마지막 경우는 불투명 픽셀의 사본 알파(250)가 발광 표시 범위에 든다
    for (const Case c : {Case{255, 255, 255, 255}, Case{245, 243, 235, 128}, Case{255, 255, 255, 250}}) {
        std::vector<uint8_t> pixels = source;
        framework::AppendSilhouette(pixels, kW, kH, c.r, c.g, c.b, c.a);
        if (pixels.size() != source.size() * 2) {
            reason = "사본을 붙인 크기가 원본의 두 배가 아니다: " + std::to_string(pixels.size());
            return false;
        }
        if (!std::equal(source.begin(), source.end(), pixels.begin())) {
            reason = "원본 픽셀이 바뀌었다";
            return false;
        }
        for (size_t i = 0; i < source.size(); i += 4) {
            const uint8_t opacity = source[i + 3] == glow ? 255 : source[i + 3];
            unsigned alpha = static_cast<unsigned>(opacity) * c.a / 255u;
            if (alpha < 255 && alpha >= 255u - framework::kGlowLevels) {
                alpha = 255;
            }
            const uint8_t* out = &pixels[source.size() + i];
            const bool ok = alpha == 0 ? (out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0)
                                       : (out[0] == c.r && out[1] == c.g && out[2] == c.b && out[3] == alpha);
            if (!ok) {
                reason = "사본 픽셀 " + std::to_string(i / 4) + " 이 실루엣 규칙과 다르다";
                return false;
            }
        }
    }
    return true;
}

// UTF-8 이어지는 바이트(10xxxxxx). 검사 대상(framework::IsCodepointStart)과 따로 판정한다
bool IsContinuationByte(char c) {
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

// 글리프 수 x 6 을 폭으로 보는 가짜 폰트. raylib 처럼 온전한 코드 포인트는 한 글리프(한글도 '?' 한 칸),
// 끊긴 UTF-8 은 바이트마다 '?' 한 글리프로 센다. 그래서 글자 중간에서 자르면 오히려 넓어질 수 있다
int FakeTextWidth(const std::string& s) {
    int glyphs = 0;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char lead = static_cast<unsigned char>(s[i]);
        size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (IsContinuationByte(s[i]) || i + length > s.size()) {
            length = 1;
        } else {
            for (size_t k = 1; k < length; ++k) {
                if (!IsContinuationByte(s[i + k])) {
                    length = 1;
                    break;
                }
            }
        }
        glyphs++;
        i += length;
    }
    return glyphs * 6;
}

bool RunFitToWidthTest(std::string& reason) {
    struct Case {
        const char* text;
        int maxWidth;
        const char* expected;
    };
    // 다 들어가는 글, 영문·한글·섞인 글을 자르는 폭, "..." 도 안 들어가는 폭, 빈 글(자리 잡기 값)
    const Case cases[] = {
        {"abc", 18, "abc"},
        {"abcdefgh", 30, "ab..."},
        {"가나다라마", 30, "가나다라마"},
        {"가나다라마", 29, "가..."},
        {"a가b나c다d라", 40, "a가b..."},
        {"가나다", 10, "..."},
        {"", 0, ""},
    };
    for (const Case& c : cases) {
        const std::string text = c.text;
        const std::string got = framework::FitToWidth(text, c.maxWidth, FakeTextWidth);
        const std::string label = "\"" + text + "\" 폭 " + std::to_string(c.maxWidth) + ": ";
        if (got != c.expected) {
            reason = label + "\"" + c.expected + "\" 이어야 하는데 \"" + got + "\" 다";
            return false;
        }
        // 잘랐으면 자른 자리가 코드 포인트 경계여야 한다(한글 글자 중간을 끊지 않는다)
        if (got != text && got.size() > 3 && IsContinuationByte(text[got.size() - 3])) {
            reason = label + "코드 포인트 중간을 잘랐다";
            return false;
        }
    }
    return true;
}

// framework::GraphicsBaselineFailure: 플랫폼마다 최소 버전 경계, 확장(데스크톱은 보지 않는다), RGBA16F 렌더 타깃을 보고
// 처음 못 미친 것 하나를 알린다. 최소 버전은 MinimumGraphicsMinor 에서 읽는다
bool RunGraphicsBaselineTest(std::string& reason) {
    using framework::GraphicsApi;
    using framework::GraphicsProbe;
    const GraphicsApi apis[] = {GraphicsApi::DesktopGl, GraphicsApi::GlEs, GraphicsApi::WebGl};
    for (const GraphicsApi api : apis) {
        const std::string label = std::string(framework::GraphicsApiName(api)) + ": ";
        const bool needsExt = api != GraphicsApi::DesktopGl;
        const GraphicsProbe ok{api, 3, framework::MinimumGraphicsMinor(api), true, true};
        auto failure = [](GraphicsProbe probe, auto&& change) {
            change(probe);
            return framework::GraphicsBaselineFailure(probe);
        };
        if (const std::string f = framework::GraphicsBaselineFailure(ok); !f.empty()) {
            reason = label + "최소 버전에서 \"" + f + "\" 로 걸렸다";
            return false;
        }
        if (!failure(ok, [](GraphicsProbe& p) { p.major = 4; p.minor = 0; }).empty()) {
            reason = label + "4.0 이 걸렸다";
            return false;
        }
        // 최소 버전 바로 아래. 확장·타깃도 없게 해서 버전이 먼저 알려지는지 본다
        const std::string below = failure(ok, [](GraphicsProbe& p) {
            if (p.minor > 0) {
                --p.minor;
            } else {
                p.major = 2;
                p.minor = 9;
            }
            p.colorBufferFloat = false;
            p.halfFloatTarget = false;
        });
        if (below.empty() || below.find("EXT_") != std::string::npos || below.find("RGBA16F") != std::string::npos) {
            reason = label + "최소 버전 아래를 버전 까닭으로 알리지 않았다: \"" + below + "\"";
            return false;
        }
        const std::string noExt = failure(ok, [](GraphicsProbe& p) {
            p.colorBufferFloat = false;
            p.halfFloatTarget = false;
        });
        if (needsExt ? noExt.find("EXT_color_buffer_float") == std::string::npos : noExt.find("RGBA16F") == std::string::npos) {
            reason = label + "확장이 없을 때 까닭이 \"" + noExt + "\" 다";
            return false;
        }
        if (!needsExt && !failure(ok, [](GraphicsProbe& p) { p.colorBufferFloat = false; }).empty()) {
            reason = label + "데스크톱이 확장 목록으로 걸렸다";
            return false;
        }
        if (failure(ok, [](GraphicsProbe& p) { p.halfFloatTarget = false; }).find("RGBA16F") == std::string::npos) {
            reason = label + "RGBA16F 렌더 타깃이 없는데 걸리지 않았다";
            return false;
        }
        const bool requirementNamesExt = framework::GraphicsRequirement(api).find("EXT_color_buffer_float") != std::string::npos;
        if (requirementNamesExt != needsExt) {
            reason = label + "기준 설명이 확장 요구와 맞지 않는다: " + framework::GraphicsRequirement(api);
            return false;
        }
    }
    return true;
}

// framework::HotReload: 바뀐 것이 없으면 false, F5 는 바로 true, 파일이 바뀌면 다음 살피는 틱에 한 번만 true
bool RunHotReloadTest(std::string& reason) {
    const fs::path dir = fs::temp_directory_path() / "loom_hot_reload_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    auto writeFile = [](const fs::path& path, std::string_view text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    auto fail = [&](const char* why) {
        reason = why;
        fs::remove_all(dir, ec);
        return false;
    };
    writeFile(dir / "a.loom", "a");
    const int pollTicks = 3;  // 자리 잡기 값
    framework::HotReload reload(pollTicks);
    reload.Watch({dir});
    const framework::InputState idle{};
    framework::InputState f5{};
    f5.pressed = framework::Mask(framework::Button::Reload);
    for (int t = 0; t < pollTicks * 2; ++t) {
        if (reload.Update(idle)) {
            return fail("바뀐 것이 없는데 다시 읽으라고 했다");
        }
    }
    if (!reload.Update(f5)) {
        return fail("F5 를 눌렀는데 다시 읽으라고 하지 않았다");
    }
    // 크기가 바뀌므로 다음 폴링이 알아챈다
    writeFile(dir / "a.loom", "ab");
    int fired = 0;
    int firstTick = -1;
    for (int t = 1; t <= pollTicks * 2; ++t) {
        if (reload.Update(idle)) {
            ++fired;
            if (firstTick < 0) {
                firstTick = t;
            }
        }
    }
    if (fired != 1 || firstTick > pollTicks) {
        return fail("파일이 바뀐 뒤 한 간격 안에 한 번만 다시 읽으라고 하지 않았다");
    }
    fs::remove_all(dir, ec);
    return true;
}

// 월드 좌표 규약 도우미: 반올림 방향이 부호와 무관하고, 칸 번호는 음수에서도 아래로 내리고, 초당 값과 초가 틱으로 맞게 바뀐다
bool RunWorldSpaceTest(std::string& reason) {
    using namespace framework;
    struct SnapCase {
        float v;
        int want;
    };
    const SnapCase snaps[] = {{0.49f, 0}, {0.5f, 1}, {2.5f, 3}, {-0.49f, 0}, {-0.5f, 0}, {-0.51f, -1}, {-1.5f, -1}};
    for (const SnapCase& c : snaps) {
        if (SnapToPixel(c.v) != c.want) {
            reason = "SnapToPixel(" + std::to_string(c.v) + ") 이 " + std::to_string(SnapToPixel(c.v)) + " 이다(기대 " +
                     std::to_string(c.want) + ")";
            return false;
        }
    }
    // 정수 픽셀만큼 옮겨도 반올림 결과가 같이 옮겨진다. 0 을 지나는 카메라에서도 오브젝트 간격이 흔들리지 않는다
    for (float v = -40.0f; v < 40.0f; v += 0.25f) {
        if (SnapToPixel(v + 16.0f) != SnapToPixel(v) + 16 || ToScreen(v, -7) != SnapToPixel(v) + 7) {
            reason = "정수만큼 옮긴 좌표의 반올림이 따라 옮겨지지 않는다: " + std::to_string(v);
            return false;
        }
    }
    // 바닥 y = base + slope × x 에 선 발은 그린 x 의 바닥 높이를 반올림한 자리에 그린다(평지는 발 높이 그대로 반올림)
    for (const float slope : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
        const float base = 100.25f;  // 자리 잡기 값
        for (float x = -20.0f; x < 20.0f; x += 0.125f) {
            const int want = SnapToPixel(base + slope * static_cast<float>(SnapToPixel(x)));
            if (SnapFootY(x, base + slope * x, slope) != want) {
                reason = "SnapFootY 가 그린 x 의 바닥에 발을 두지 않는다: 기울기 " + std::to_string(slope) + ", x " +
                         std::to_string(x);
                return false;
            }
        }
    }

    const int tileSize = 16;  // 자리 잡기 값
    if (WorldToTile(-0.1f, tileSize) != -1 || WorldToTile(0.0f, tileSize) != 0 ||
        WorldToTile(static_cast<float>(tileSize) - 0.01f, tileSize) != 0 ||
        WorldToTile(static_cast<float>(tileSize), tileSize) != 1) {
        reason = "WorldToTile 이 칸 경계·음수 좌표를 아래로 내리지 않는다";
        return false;
    }
    for (int t = -3; t <= 3; ++t) {
        if (WorldToTile(TileCenter(t, tileSize), tileSize) != t || WorldToTile(TileOrigin(t, tileSize), tileSize) != t ||
            TileCenter(t, tileSize) - TileOrigin(t, tileSize) != static_cast<float>(tileSize) / 2.0f) {
            reason = "칸 번호 " + std::to_string(t) + " 의 왼쪽 위·가운데가 그 칸으로 돌아오지 않는다";
            return false;
        }
    }

    if (MinEdge(10.0f, 6.0f) != 7.0f || MaxEdge(10.0f, 6.0f) != 13.0f || CenterFromMinEdge(7.0f, 6.0f) != 10.0f ||
        CenterFromMaxEdge(13.0f, 6.0f) != 10.0f) {
        reason = "가운데 기준 모서리 계산이 틀렸다";
        return false;
    }
    // 가운데 기준 사각형: 모서리, 겹침(넓이가 있어야 겹친다, 변이 맞닿기만 하면 아니다)
    struct Box {
        float x, y, w, h;
    };
    const Box a{10.0f, 20.0f, 6.0f, 8.0f};
    if (Left(a) != 7.0f || Right(a) != 13.0f || Top(a) != 16.0f || Bottom(a) != 24.0f) {
        reason = "가운데 기준 사각형의 모서리가 틀렸다";
        return false;
    }
    const Box touching{a.x + a.w, a.y, a.w, a.h};
    const Box overlapping{a.x + a.w - 0.5f, a.y + a.h - 0.5f, a.w, a.h};
    const Box below{a.x, a.y + a.h, a.w, a.h};
    if (BoxesOverlap(a, touching) || BoxesOverlap(a, below) || !BoxesOverlap(a, overlapping) ||
        !BoxesOverlap(overlapping, a) || !BoxesOverlap(a, a)) {
        reason = "가운데 기준 사각형 겹침 판정이 틀렸다(맞닿음은 겹침이 아니다)";
        return false;
    }

    // 초당 값을 kTickRate 틱 동안 더하면 1 초 만큼 간다. 틱 레이트의 배수인 값은 정확히 나뉜다
    const float perSecond = static_cast<float>(kTickRate) * 1.5f;
    if (PerTick(perSecond) != 1.5f) {
        reason = "PerTick 이 틱 레이트의 배수를 정확히 나누지 않는다";
        return false;
    }
    float moved = 0.0f;
    for (int t = 0; t < kTickRate; ++t) {
        moved += PerTick(perSecond);
    }
    if (std::fabs(moved - perSecond) > 1e-3f) {
        reason = "PerTick 을 1 초 동안 더한 값이 초당 값과 다르다: " + std::to_string(moved);
        return false;
    }
    if (SecondsToTicks(1.0f) != kTickRate || SecondsToTicks(0.5f) != kTickRate / 2 || SecondsToTicks(0.0f) != 0 ||
        SecondsToTicks(-1.0f) != -kTickRate || kTickSeconds * static_cast<float>(kTickRate) != 1.0f) {
        reason = "초와 틱 변환이 틀렸다";
        return false;
    }
    return true;
}

// 판정 모양: 원·사각형 겹침은 넓이가 있어야 하고(맞닿음은 아니다), 선분은 처음 들어가는 비율을 준다(시작점이 안이면 0)
bool RunHitShapesTest(std::string& reason) {
    using namespace framework;
    struct Circle {
        float x, y, radius;
    };
    struct Box {
        float x, y, w, h;
    };
    const Circle c{0.0f, 0.0f, 5.0f};
    if (!CirclesOverlap(c, Circle{9.0f, 0.0f, 5.0f}) || CirclesOverlap(c, Circle{10.0f, 0.0f, 5.0f}) ||
        CirclesOverlap(c, Circle{8.0f, 8.0f, 5.0f}) || !CirclesOverlap(c, c)) {
        reason = "원끼리 겹침 판정이 틀렸다";
        return false;
    }
    // 가운데 (20, 0), 크기 10x10: 왼쪽 변 x = 15, 모서리 (15, -5)
    const Box b{20.0f, 0.0f, 10.0f, 10.0f};
    const float diagonal = 5.0f / std::sqrt(2.0f);
    struct OverlapCase {
        Circle circle;
        bool expect;
        const char* what;
    };
    const OverlapCase overlaps[] = {
        {{12.0f, 0.0f, 4.0f}, true, "왼쪽 변에 걸친 원"},
        {{10.0f, 0.0f, 5.0f}, false, "왼쪽 변에 맞닿은 원"},
        {{20.0f, 0.0f, 1.0f}, true, "사각형 안의 원"},
        // 모서리 바깥 대각선: 감싼 사각형은 겹치지만 모서리까지 거리가 반지름보다 길다
        {{15.0f - diagonal - 0.5f, -5.0f - diagonal - 0.5f, 5.0f}, false, "모서리 바깥 대각선의 원"},
        {{15.0f - diagonal + 0.5f, -5.0f - diagonal + 0.5f, 5.0f}, true, "모서리에 걸친 원"},
    };
    for (const OverlapCase& o : overlaps) {
        if (CircleBoxOverlap(o.circle, b) != o.expect) {
            reason = std::string("CircleBoxOverlap 이 틀렸다: ") + o.what;
            return false;
        }
    }
    struct SegmentCase {
        float x0, y0, x1, y1;
        bool expect;
        float t;
        const char* what;
    };
    // 선분 x 0 → 40 이 왼쪽 변 x = 15 에 닿는 비율은 15/40 이다
    const SegmentCase boxSegments[] = {
        {0.0f, 0.0f, 40.0f, 0.0f, true, 15.0f / 40.0f, "가로로 지나는 선분"},
        {20.0f, 0.0f, 40.0f, 0.0f, true, 0.0f, "사각형 안에서 시작하는 선분"},
        {0.0f, 0.0f, 10.0f, 0.0f, false, 0.0f, "사각형 앞에서 끝나는 선분"},
        {0.0f, -5.0f, 40.0f, -5.0f, false, 0.0f, "위 변을 따라가는 선분"},
        {20.0f, -20.0f, 20.0f, 20.0f, true, 15.0f / 40.0f, "세로로 지나는 선분"},
        {0.0f, -20.0f, 40.0f, 20.0f, true, 15.0f / 40.0f, "모서리를 지나 들어가는 대각선 선분"},
        {0.0f, -30.0f, 30.0f, 0.0f, false, 0.0f, "모서리만 스치는 대각선 선분"},
    };
    for (const SegmentCase& s : boxSegments) {
        float t = -1.0f;
        const bool hit = SegmentHitsBox(s.x0, s.y0, s.x1, s.y1, b, t);
        if (hit != s.expect || (hit && std::fabs(t - s.t) > 1e-4f)) {
            reason = std::string("SegmentHitsBox 가 틀렸다: ") + s.what + " (t " + std::to_string(t) + ")";
            return false;
        }
    }
    // 원 가운데 (20, 0), 반지름 5: 선분 x 0 → 40 이 x = 15 에서 들어간다
    const Circle target{20.0f, 0.0f, 5.0f};
    const SegmentCase circleSegments[] = {
        {0.0f, 0.0f, 40.0f, 0.0f, true, 15.0f / 40.0f, "가운데를 지나는 선분"},
        {40.0f, 0.0f, 0.0f, 0.0f, true, 15.0f / 40.0f, "반대쪽에서 오는 선분"},
        {21.0f, 0.0f, 40.0f, 0.0f, true, 0.0f, "원 안에서 시작하는 선분"},
        {0.0f, 0.0f, 10.0f, 0.0f, false, 0.0f, "원 앞에서 끝나는 선분"},
        {30.0f, 0.0f, 40.0f, 0.0f, false, 0.0f, "원 뒤에서 멀어지는 선분"},
        {0.0f, 5.0f, 40.0f, 5.0f, false, 0.0f, "원에 접하는 선분"},
        {0.0f, 3.0f, 40.0f, 3.0f, true, 16.0f / 40.0f, "가운데를 비켜 지나는 선분"},
    };
    for (const SegmentCase& s : circleSegments) {
        float t = -1.0f;
        const bool hit = SegmentHitsCircle(s.x0, s.y0, s.x1, s.y1, target, t);
        if (hit != s.expect || (hit && std::fabs(t - s.t) > 1e-4f)) {
            reason = std::string("SegmentHitsCircle 이 틀렸다: ") + s.what + " (t " + std::to_string(t) + ")";
            return false;
        }
    }
    return true;
}

bool RunChoicePromptAndSlotReentryEdgeTest(std::string& reason) {
    // ChoicePrompt: 모두 빈 문자열일 때 Answer() 가 OOB 없이 미응답으로 남는다
    loom::ChoicePrompt prompt;
    prompt.Ask({"", ""});
    prompt.Answer();
    if (prompt.answered || !prompt.open) {
        reason = "모든 선택지가 빈 문자열인데 Answer() 가 응답됨";
        return false;
    }

    // ScriptSlot: exit 안 재진입 Spawn 시 새 핸들을 지우지 않는다
    loom::ScriptRuntime runtime;
    loom::ScriptSlot slot;
    runtime.Host().Bind("RespawnSlot", [&]() { slot.Spawn(*runtime.Scheduler(), "Next"); });
    const char* src = R"(
script First {
    initial state Run { exit { RespawnSlot(); } }
}
script Next {
    initial state Run { update { } }
}
)";
    std::string err;
    if (!runtime.LoadSource(src, err, 60)) {
        reason = "ScriptSlot 재진입 테스트 컴파일 실패: " + err;
        return false;
    }
    slot.Spawn(*runtime.Scheduler(), "First");
    runtime.Tick();
    slot.Despawn(runtime.Scheduler());
    if (!slot.IsAlive(runtime.Scheduler())) {
        reason = "exit 재진입 Spawn 후 새 핸들이 지워짐";
        return false;
    }
    return true;
}

// 키=값 줄: 버리는 줄, 같은 키의 마지막 값과 처음 자리, 값 바꾸기·더하기, 불·정수 읽기 규칙
bool RunOptionsTextTest(std::string& reason) {
    framework::OptionsText text =
        framework::OptionsText::Parse("b=2\r\n# note\nno equals\n=nokey\na=1\nb=3\nempty=\nlast=x");
    if (text.Size() != 4) {
        reason = "키 4개(b, a, empty, last)여야 하는데 " + std::to_string(text.Size()) + "개다";
        return false;
    }
    if (text.Serialize() != "b=3\na=1\nempty=\nlast=x\n") {
        reason = "같은 키는 마지막 값이 처음 자리에 남아야 한다: " + text.Serialize();
        return false;
    }
    text.Set("a", "9");
    text.Set("new", "v\nrest");
    if (text.Serialize() != "b=3\na=9\nempty=\nlast=x\nnew=v\n") {
        reason = "있는 키는 자리를 지키고 새 키는 끝에 붙어야 한다(값의 줄바꿈 뒤는 버린다): " + text.Serialize();
        return false;
    }
    if (!text.GetBool("missing", true) || text.GetBool("missing", false) || text.GetBool("last", false)) {
        reason = "없는 키와 1·0 이 아닌 값은 fallback 이어야 한다";
        return false;
    }
    text.SetBool("on", true);
    text.SetBool("off", false);
    if (!text.GetBool("on", false) || text.GetBool("off", true)) {
        reason = "SetBool 로 쓴 값을 GetBool 이 그대로 읽어야 한다";
        return false;
    }
    struct IntCase {
        const char* value;
        int expected;
    };
    // [0, 10] 범위, fallback 5: 범위 안, 위·아래로 넘침(자른다), 숫자 아님·뒤에 글자·빈 값(fallback)
    const IntCase intCases[] = {{"7", 7}, {"99", 10}, {"-3", 0}, {"x", 5}, {"4x", 5}, {"", 5}};
    for (const IntCase& c : intCases) {
        text.Set("n", c.value);
        const int got = text.GetInt("n", 5, 0, 10);
        if (got != c.expected) {
            reason = std::string("GetInt(\"") + c.value + "\") 은 " + std::to_string(c.expected) + " 이어야 하는데 " +
                     std::to_string(got) + " 다";
            return false;
        }
    }
    return true;
}

// 공통 옵션: 기본값, 왕복, 다른 키 보존, 옛 음소거 파일, 음량 자르기, 마스터 볼륨 곡선
bool RunGameOptionsTest(std::string& reason) {
    framework::GameOptions defaults;
    defaults.volume = framework::kVolumeSteps / 2;
    defaults.bloom = false;
    defaults.integerScaling = false;
    if (framework::ReadGameOptions(framework::OptionsText{}, defaults) != defaults) {
        reason = "빈 파일은 넘긴 기본값을 그대로 돌려줘야 한다";
        return false;
    }

    framework::GameOptions changed;
    changed.volume = framework::kVolumeSteps - 1;
    changed.muted = !changed.muted;
    changed.fullscreen = !changed.fullscreen;
    changed.bloom = !changed.bloom;
    changed.crt = !changed.crt;
    changed.integerScaling = !changed.integerScaling;
    framework::OptionsText text = framework::OptionsText::Parse("game.difficulty=hard\n");
    framework::WriteGameOptions(text, changed);
    const framework::OptionsText reread = framework::OptionsText::Parse(text.Serialize());
    if (framework::ReadGameOptions(reread) != changed) {
        reason = "쓴 옵션을 다시 읽으면 같아야 한다: " + text.Serialize();
        return false;
    }
    if (reread.Get("game.difficulty") != "hard" || text.Serialize().rfind("game.difficulty=hard\n", 0) != 0) {
        reason = "공통 옵션을 써도 다른 키는 제자리에 남아야 한다: " + text.Serialize();
        return false;
    }

    const framework::GameOptions legacy = framework::ReadGameOptions(framework::OptionsText::Parse("muted=1\n"));
    framework::GameOptions expectedLegacy;
    expectedLegacy.muted = true;
    if (legacy != expectedLegacy) {
        reason = "muted 만 있는 파일은 음소거만 켜고 나머지는 기본값이어야 한다";
        return false;
    }
    if (framework::ReadGameOptions(framework::OptionsText::Parse("volume=99\n")).volume != framework::kVolumeSteps) {
        reason = "음량은 kVolumeSteps 로 잘라야 한다";
        return false;
    }

    framework::GameOptions o;
    o.volume = framework::kVolumeSteps;
    if (framework::MasterVolumeGain(o) != 1.0f) {
        reason = "최대 음량은 마스터 볼륨 1 이어야 한다";
        return false;
    }
    o.muted = true;
    if (framework::MasterVolumeGain(o) != 0.0f) {
        reason = "음소거면 마스터 볼륨 0 이어야 한다";
        return false;
    }
    o.muted = false;
    float prev = -1.0f;
    for (int v = 0; v <= framework::kVolumeSteps; ++v) {
        o.volume = v;
        const float gain = framework::MasterVolumeGain(o);
        if ((v == 0 && gain != 0.0f) || gain <= prev || gain > 1.0f) {
            reason = "음량 단계 " + std::to_string(v) + " 의 마스터 볼륨 " + std::to_string(gain) +
                     " 이 0 에서 1 까지 단계마다 늘지 않는다";
            return false;
        }
        prev = gain;
    }
    return true;
}

// 설정 화면: 지원하는 옵션만 줄이 되고, 방향은 문턱을 넘는 순간에만 한 칸 움직이며, 음량은 범위 안에서 한 단계씩,
// 켜고 끄는 줄은 좌우·확정으로 뒤집는다
bool RunOptionsMenuTest(std::string& reason) {
    using framework::OptionRow;
    if (framework::OptionRows({}) != std::vector<OptionRow>{OptionRow::Volume, OptionRow::Sound, OptionRow::IntegerScaling}) {
        reason = "지원 옵션이 없으면 음량·소리·정수 배율 줄만 있어야 한다";
        return false;
    }
    const framework::OptionsSupport all{true, true, true};
    const std::vector<OptionRow> allRows = {OptionRow::Volume,         OptionRow::Sound, OptionRow::Fullscreen,
                                            OptionRow::IntegerScaling, OptionRow::Bloom, OptionRow::Crt};
    if (framework::OptionRows(all) != allRows) {
        reason = "모두 지원하면 음량·소리·전체 화면·정수 배율·블룸·CRT 순서여야 한다";
        return false;
    }

    framework::OptionsMenu menu;
    framework::GameOptions options;
    // 연 순간 누르고 있던 아래 방향은 뗄 때까지 커서를 옮기지 않는다
    menu.Open(all, 0.0f, 1.0f);
    menu.Step(0.0f, 1.0f, false, options);
    if (menu.cursor != 0) {
        reason = "연 순간 누르고 있던 방향으로 커서가 움직였다";
        return false;
    }
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(0.0f, 1.0f, false, options);
    if (menu.Current() != OptionRow::Sound) {
        reason = "아래를 누르고 있는 동안 한 칸만 움직여야 한다";
        return false;
    }
    // 위로 두 번 누르면 맨 위를 지나 맨 아래로 돈다
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, -1.0f, false, options);
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, -1.0f, false, options);
    if (menu.Current() != OptionRow::Crt) {
        reason = "맨 위에서 위로 가면 맨 아래 줄로 돌아야 한다";
        return false;
    }
    // 문턱을 넘지 않는 기울임은 무시한다
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, framework::OptionsMenu::kMenuAxisThreshold, false, options);
    if (menu.Current() != OptionRow::Crt) {
        reason = "문턱 이하 기울임으로 커서가 움직였다";
        return false;
    }

    // 음량: 오른쪽은 kVolumeSteps 에서 멈추고 바뀌지 않으면 거짓, 왼쪽은 0 에서 멈춘다
    menu.Open(all);
    options = {};
    if (menu.Step(1.0f, 0.0f, false, options) || options.volume != framework::kVolumeSteps) {
        reason = "최대 음량에서 오른쪽은 아무것도 바꾸지 않아야 한다";
        return false;
    }
    for (int i = 0; i < framework::kVolumeSteps + 2; ++i) {
        menu.Step(0.0f, 0.0f, false, options);
        menu.Step(-1.0f, 0.0f, false, options);
    }
    if (options.volume != 0) {
        reason = "왼쪽을 거듭 누르면 음량이 0 에서 멈춰야 한다: " + std::to_string(options.volume);
        return false;
    }
    menu.Step(0.0f, 0.0f, false, options);
    if (!menu.Step(1.0f, 0.0f, false, options) || options.volume != 1) {
        reason = "오른쪽 한 번에 음량이 한 단계 올라야 한다";
        return false;
    }
    if (menu.Step(1.0f, 0.0f, false, options) || menu.Step(0.0f, 0.0f, true, options) || options.volume != 1) {
        reason = "음량 줄은 누르고 있는 오른쪽과 확정으로 바뀌지 않아야 한다";
        return false;
    }

    // 켜고 끄는 줄: 소리는 muted 의 반대이고, 왼쪽·오른쪽·확정 모두 뒤집는다
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(0.0f, 0.0f, false, options);
    if (menu.Current() != OptionRow::Sound || !framework::OptionRowOn(OptionRow::Sound, options)) {
        reason = "기본값에서 소리 줄은 켜짐이어야 한다";
        return false;
    }
    if (!menu.Step(0.0f, 0.0f, true, options) || !options.muted) {
        reason = "확정으로 소리를 꺼야 한다";
        return false;
    }
    if (!menu.Step(-1.0f, 0.0f, false, options) || options.muted) {
        reason = "왼쪽으로 소리를 다시 켜야 한다";
        return false;
    }
    if (menu.Step(-1.0f, 0.0f, false, options) || options.muted) {
        reason = "누르고 있는 왼쪽으로 다시 뒤집혔다";
        return false;
    }
    // 위아래와 좌우가 같은 틱에 들어오면 커서만 옮긴다
    menu.Step(0.0f, 0.0f, false, options);
    const framework::GameOptions before = options;
    if (menu.Step(1.0f, 1.0f, false, options) || options != before || menu.Current() != OptionRow::Fullscreen) {
        reason = "대각 입력은 커서만 옮기고 값을 바꾸지 않아야 한다";
        return false;
    }
    menu.Step(0.0f, 0.0f, false, options);
    if (!menu.Step(0.0f, 0.0f, true, options) || !options.fullscreen) {
        reason = "확정으로 전체 화면을 켜야 한다";
        return false;
    }
    // 정수 배율 줄은 기본값이 켜짐이고 오른쪽으로 끈다
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(0.0f, 0.0f, false, options);
    if (menu.Current() != OptionRow::IntegerScaling || !framework::OptionRowOn(OptionRow::IntegerScaling, options)) {
        reason = "전체 화면 아래는 켜진 정수 배율 줄이어야 한다";
        return false;
    }
    if (!menu.Step(1.0f, 0.0f, false, options) || options.integerScaling ||
        framework::OptionRowOn(OptionRow::IntegerScaling, options)) {
        reason = "오른쪽으로 정수 배율을 꺼야 한다";
        return false;
    }
    return true;
}

// 화면 흔들림: 남은 세기보다 약한 흔들림은 버리고, 세기는 남은 틱에 비례해 줄며, 오프셋은 남은 틱만으로 정해진다
bool RunScreenShakeTest(std::string& reason) {
    constexpr float kEps = 1e-5f;
    framework::ScreenShake shake;
    auto [zx, zy] = shake.Offset();
    if (shake.Active() || zx != 0.0f || zy != 0.0f) {
        reason = "빈 흔들림의 오프셋이 0 이 아니다";
        return false;
    }
    shake.Add(0.0f, 5);
    shake.Add(3.0f, 0);
    if (shake.Active()) {
        reason = "세기나 틱이 0 인 흔들림이 걸렸다";
        return false;
    }

    shake.Add(4.0f, 8);
    if (!shake.Active() || std::fabs(shake.Amplitude() - 4.0f) > kEps) {
        reason = "처음 건 흔들림의 세기가 시작 세기와 다르다";
        return false;
    }
    // 오프셋 크기는 남은 세기이고, 세로는 가로의 비율만큼이다
    const framework::ShakeOffset first = shake.Offset();
    if (std::fabs(std::fabs(first.x) - shake.Amplitude()) > kEps ||
        std::fabs(std::fabs(first.y) - shake.Amplitude() * framework::ScreenShake::kVerticalRatio) > kEps) {
        reason = "오프셋 크기가 남은 세기와 맞지 않는다";
        return false;
    }
    // 틱마다 가로 부호가 바뀌고, 세기는 남은 틱에 비례해 줄어든다
    for (int i = 1; i < 8; ++i) {
        const framework::ShakeOffset before = shake.Offset();
        shake.Step();
        const framework::ShakeOffset after = shake.Offset();
        if ((before.x > 0.0f) == (after.x > 0.0f)) {
            reason = "틱이 지났는데 가로 오프셋 부호가 그대로다";
            return false;
        }
        const float expected = 4.0f * static_cast<float>(8 - i) / 8.0f;
        if (std::fabs(shake.Amplitude() - expected) > kEps) {
            reason = std::format("{} 틱 뒤 세기가 선형으로 줄지 않았다({} != {})", i, shake.Amplitude(), expected);
            return false;
        }
    }
    // 같은 남은 틱이면 같은 오프셋이다
    framework::ScreenShake twin;
    twin.Add(4.0f, 8);
    for (int i = 0; i < 7; ++i) {
        twin.Step();
    }
    if (twin.Offset().x != shake.Offset().x || twin.Offset().y != shake.Offset().y) {
        reason = "같은 남은 틱인데 오프셋이 다르다";
        return false;
    }

    // 남은 세기보다 약하면 버리고, 같거나 세면 처음부터 다시 시작한다
    framework::ScreenShake strong;
    strong.Add(4.0f, 8);
    strong.Step();
    strong.Step();
    const float remaining = strong.Amplitude();
    strong.Add(remaining - 0.5f, 20);
    if (strong.ticks != 6 || strong.totalTicks != 8) {
        reason = "남은 세기보다 약한 흔들림이 덮어썼다";
        return false;
    }
    strong.Add(remaining, 3);
    if (strong.ticks != 3 || strong.totalTicks != 3 || std::fabs(strong.Amplitude() - remaining) > kEps) {
        reason = "남은 세기와 같은 흔들림이 다시 시작하지 않았다";
        return false;
    }

    // 끝까지 줄면 멈추고, 틱을 더 보내도 음수가 되지 않는다. Clear 는 바로 멈춘다
    for (int i = 0; i < 10; ++i) {
        strong.Step();
    }
    auto [ex, ey] = strong.Offset();
    if (strong.Active() || strong.ticks != 0 || ex != 0.0f || ey != 0.0f) {
        reason = "다 줄어든 흔들림이 남아 있다";
        return false;
    }
    shake.Clear();
    if (shake.Active() || shake.Amplitude() != 0.0f) {
        reason = "Clear 뒤에도 흔들림이 남아 있다";
        return false;
    }
    return true;
}

// 가상 스틱 방향 판정: 데드존 밖이면 어느 각도에서도 빈틈이 없고(손가락이 조금 비켜도 멈추지 않는다), 모드마다 축 값이 규칙대로다
bool RunTouchStickAxesTest(std::string& reason) {
    using framework::TouchStickAxes;
    using framework::TouchStickMode;
    using framework::TouchVec;
    constexpr float kPi = 3.14159265358979f;
    constexpr float kDeadZone = 10.0f;
    constexpr float kEps = 1e-4f;
    for (const TouchStickMode mode : {TouchStickMode::EightWay, TouchStickMode::Analog, TouchStickMode::Horizontal}) {
        const TouchVec inside = TouchStickAxes({kDeadZone * 0.7f, kDeadZone * 0.7f}, kDeadZone, mode);
        if (inside.x != 0.0f || inside.y != 0.0f) {
            reason = "데드존 안인데 기울었다";
            return false;
        }
    }
    auto sign = [](float v) { return v > 0.0f ? 1.0f : (v < 0.0f ? -1.0f : 0.0f); };
    bool seen[3][3] = {};
    // 칸 경계(22.5도 + 45도 배수, 60도 등)를 피해 4분의 1도 비킨 각도로 한 바퀴 돈다
    for (int i = 0; i < 360; ++i) {
        const float deg = static_cast<float>(i) + 0.25f;
        const float a = deg * kPi / 180.0f;
        const TouchVec offset{std::cos(a) * kDeadZone * 3.0f, std::sin(a) * kDeadZone * 3.0f};
        const std::string where = std::to_string(i) + "도: ";

        const TouchVec eight = TouchStickAxes(offset, kDeadZone, TouchStickMode::EightWay);
        if (eight.x == 0.0f && eight.y == 0.0f) {
            reason = where + "8방향 스틱이 데드존 밖에서 멈췄다";
            return false;
        }
        // 가장 가까운 45도 칸의 방향과 같아야 한다
        const float sector = std::round(deg / 45.0f) * 45.0f * kPi / 180.0f;
        const float wantX = std::round(std::cos(sector));
        const float wantY = std::round(std::sin(sector));
        if (eight.x != wantX || eight.y != wantY) {
            reason = where + "8방향 스틱이 가장 가까운 45도 칸의 방향이 아니다";
            return false;
        }
        seen[static_cast<int>(eight.x) + 1][static_cast<int>(eight.y) + 1] = true;

        const TouchVec side = TouchStickAxes(offset, kDeadZone, TouchStickMode::Horizontal);
        if ((side.x != 0.0f) == (side.y != 0.0f)) {
            reason = where + "좌우 우선 스틱이 축 하나만 켜지 않았다";
            return false;
        }
        if (sign(side.x) != (side.x != 0.0f ? sign(offset.x) : 0.0f) ||
            sign(side.y) != (side.y != 0.0f ? sign(offset.y) : 0.0f)) {
            reason = where + "좌우 우선 스틱의 방향이 기운 쪽과 다르다";
            return false;
        }
        // 수평에서 45도 안은 반드시 좌우다(대각은 좌우로 본다)
        const float fromHorizontal = std::atan2(std::abs(offset.y), std::abs(offset.x)) * 180.0f / kPi;
        if (fromHorizontal < 45.0f && side.x == 0.0f) {
            reason = where + "좌우 우선 스틱이 수평에 가까운데 위아래로 읽었다";
            return false;
        }
        if (fromHorizontal > 80.0f && side.y == 0.0f) {
            reason = where + "좌우 우선 스틱이 수직에 가까운데 좌우로 읽었다";
            return false;
        }

        const TouchVec analog = TouchStickAxes(offset, kDeadZone, TouchStickMode::Analog);
        const float len = std::sqrt(offset.x * offset.x + offset.y * offset.y);
        if (!(std::abs(analog.x - offset.x / len) <= kEps) || !(std::abs(analog.y - offset.y / len) <= kEps)) {
            reason = where + "아날로그 스틱이 기운 방향의 단위 벡터가 아니다";
            return false;
        }
    }
    for (int x = 0; x < 3; ++x) {
        for (int y = 0; y < 3; ++y) {
            if ((x != 1 || y != 1) && !seen[x][y]) {
                reason = "8방향 스틱이 여덟 방향을 다 내지 않았다";
                return false;
            }
        }
    }
    return true;
}

// 가상 스틱이 손가락을 잡는 규칙: 영역 안에서 닿기 시작한 손가락만 잡고, 잡은 손가락은 영역 밖으로 나가도 놓지 않으며,
// 받침은 멀어지는 손가락을 따라온다. 다른 손가락은 잡은 손가락을 빼앗지 못한다
bool RunTouchStickCaptureTest(std::string& reason) {
    using framework::TouchPoint;
    using framework::TouchStick;
    using framework::TouchStickGeometry;
    using framework::TouchStickMode;
    using framework::TouchVec;
    TouchStickGeometry g;
    g.rest = {100.0f, 300.0f};
    g.radius = 50.0f;
    g.deadZone = 10.0f;
    g.zone = {0.0f, 0.0f, 400.0f, 400.0f};
    constexpr TouchStickMode kMode = TouchStickMode::EightWay;
    constexpr float kEps = 1e-3f;
    TouchStick stick;
    auto step = [&](std::initializer_list<TouchPoint> points, bool capture = true) {
        const std::vector<TouchPoint> list(points);
        return stick.Update(g, list, kMode, capture);
    };
    auto same = [&](TouchVec v, float x, float y) { return std::abs(v.x - x) < kEps && std::abs(v.y - y) < kEps; };

    // 영역 밖에서 닿은 손가락은 영역 안으로 미끄러져 들어와도 잡지 않는다
    if (!same(step({{1, {600.0f, 300.0f}}}), 0.0f, 0.0f) || stick.Held()) {
        reason = "영역 밖에서 닿은 손가락을 잡았다";
        return false;
    }
    if (!same(step({{1, {50.0f, 300.0f}}}), 0.0f, 0.0f) || stick.Held()) {
        reason = "영역 밖에서 닿아 미끄러져 들어온 손가락을 잡았다";
        return false;
    }
    step({});

    // 쉬는 받침 원 안에서 닿으면 받침은 그 자리이고 바로 기운다
    if (!same(step({{2, {g.rest.x + 30.0f, g.rest.y}}}), 1.0f, 0.0f) || !stick.Held() || stick.HeldId() != 2 ||
        !same(stick.Base(), g.rest.x, g.rest.y)) {
        reason = "받침 원 안에서 닿았는데 받침이 쉬는 자리에서 오른쪽으로 기울지 않았다";
        return false;
    }
    // 영역 밖으로 멀리 나가도 놓지 않고, 받침이 반지름만큼 뒤에서 따라온다
    if (!same(step({{2, {900.0f, 300.0f}}}), 1.0f, 0.0f) || !stick.Held() ||
        !same(stick.Base(), 900.0f - g.radius, 300.0f)) {
        reason = "잡은 손가락이 영역 밖으로 나가자 놓쳤거나 받침이 따라오지 않았다";
        return false;
    }
    // 따라온 받침 덕에 조금만 되돌아가도 반대로 기운다
    if (!same(step({{2, {900.0f - g.radius - g.deadZone * 2.0f, 300.0f}}}), -1.0f, 0.0f)) {
        reason = "받침을 지나 되돌아갔는데 왼쪽으로 기울지 않았다";
        return false;
    }
    // 다른 손가락이 영역 안에서 닿아도 잡은 손가락을 빼앗지 못한다
    const TouchVec kept = step({{3, {50.0f, 50.0f}}, {2, {900.0f - g.radius - g.deadZone * 2.0f, 300.0f}}});
    if (!same(kept, -1.0f, 0.0f) || stick.HeldId() != 2) {
        reason = "다른 손가락이 잡은 손가락을 빼앗았다";
        return false;
    }
    // 잡은 손가락을 떼면 영역 안에서 닿아 있던 손가락을 잡고, 받침이 그 아래로 옮겨 가 기울지 않는다
    if (!same(step({{3, {50.0f, 50.0f}}}), 0.0f, 0.0f) || !stick.Held() || stick.HeldId() != 3 ||
        !same(stick.Base(), 50.0f, 50.0f)) {
        reason = "남은 손가락을 받침을 옮겨 잡지 않았다";
        return false;
    }
    step({});
    if (stick.Held()) {
        reason = "손가락을 다 뗐는데 잡고 있다";
        return false;
    }

    // 받침 원 밖에서 닿으면 받침이 손가락 아래로 오고, 거기서 끌면 기운다
    if (!same(step({{4, {300.0f, 100.0f}}}), 0.0f, 0.0f) || !same(stick.Base(), 300.0f, 100.0f)) {
        reason = "받침 원 밖에서 닿았는데 받침이 손가락 아래로 오지 않았다";
        return false;
    }
    if (!same(step({{4, {300.0f, 100.0f - g.deadZone * 3.0f}}}), 0.0f, -1.0f)) {
        reason = "옮긴 받침에서 위로 끌었는데 위로 기울지 않았다";
        return false;
    }
    // 잡지 못하게 한 프레임은 놓고, 다음 프레임에는 같은 손가락을 받침을 옮겨 다시 잡는다
    if (!same(step({{4, {300.0f, 40.0f}}}, false), 0.0f, 0.0f) || stick.Held()) {
        reason = "잡지 못하게 한 프레임에 잡고 있다";
        return false;
    }
    if (!same(step({{4, {300.0f, 40.0f}}}), 0.0f, 0.0f) || !stick.Held() || !same(stick.Base(), 300.0f, 40.0f)) {
        reason = "영역 안에서 닿기 시작한 손가락을 다시 잡지 않았다";
        return false;
    }
    stick.Reset();
    if (stick.Held()) {
        reason = "Reset 뒤에도 잡고 있다";
        return false;
    }
    return true;
}

// 선택지를 줄 번호로 바로 답한다(터치로 줄을 고를 때). 숨긴·범위 밖 번호와 대사에는 답하지 않는다
bool RunChoicePromptAnswerAtTest(std::string& reason) {
    loom::ChoicePrompt prompt;
    prompt.Ask({"A", "", "C"});
    prompt.AnswerAt(1);
    prompt.AnswerAt(3);
    prompt.AnswerAt(-1);
    if (prompt.answered || !prompt.open || prompt.cursor != 0) {
        reason = "숨긴 선택지나 범위 밖 번호로 답했거나 커서가 옮겨졌다";
        return false;
    }
    prompt.AnswerAt(2);
    if (!prompt.answered || prompt.open || prompt.cursor != 2) {
        reason = "보이는 2 번 선택지로 답하지 않았다";
        return false;
    }
    prompt.AnswerAt(0);
    if (prompt.cursor != 2) {
        reason = "이미 답한 질문의 커서가 다시 옮겨졌다";
        return false;
    }
    prompt.Ask({});
    prompt.AnswerAt(0);
    if (prompt.answered) {
        reason = "대사(선택지 없음)에 줄 번호로 답했다";
        return false;
    }
    return true;
}

// 터치 탭 모드: 탭 모드에서 새로 닿은 손가락만 탭이고, 탭한 손가락은 탭 모드가 끝나도 뗄 때까지 스틱·버튼에 넘기지 않는다.
// 제외 영역(일시정지 버튼)에서 닿은 손가락과 탭 모드 전부터 닿아 있던 손가락은 그대로 넘긴다
bool RunTouchTapsTest(std::string& reason) {
    using framework::TouchPoint;
    using framework::TouchRect;
    using framework::TouchTaps;
    const TouchRect pause{900.0f, 0.0f, 60.0f, 60.0f};
    TouchTaps taps;
    std::array<TouchPoint, TouchTaps::kMaxPoints> rest{};
    int restCount = 0;
    auto step = [&](std::initializer_list<TouchPoint> points, bool tapMode) {
        const std::vector<TouchPoint> list(points);
        restCount = taps.Update(list, tapMode, pause, rest);
    };
    auto passes = [&](int id) {
        for (int i = 0; i < restCount; ++i) {
            if (rest[static_cast<size_t>(i)].id == id) {
                return true;
            }
        }
        return false;
    };

    // 탭 모드가 아닐 때 닿은 손가락은 탭이 아니고, 탭 모드가 되어도 계속 넘긴다
    step({{1, {100.0f, 300.0f}}}, false);
    if (taps.Tapped() || !passes(1)) {
        reason = "탭 모드가 아닐 때 닿은 손가락을 탭으로 잡았다";
        return false;
    }
    step({{1, {100.0f, 300.0f}}}, true);
    if (taps.Tapped() || !passes(1) || taps.Holding()) {
        reason = "탭 모드 전부터 닿아 있던 손가락을 탭으로 잡았다";
        return false;
    }
    // 탭 모드에서 새로 닿은 손가락은 그 프레임에만 탭이고, 닿아 있는 동안 넘기지 않는다
    step({{1, {100.0f, 300.0f}}, {2, {500.0f, 400.0f}}}, true);
    if (!taps.Tapped() || taps.TapPos().x != 500.0f || taps.TapPos().y != 400.0f || passes(2) || !passes(1) ||
        !taps.Holding()) {
        reason = "탭 모드에서 새로 닿은 손가락을 그 자리의 탭으로 잡지 않았다";
        return false;
    }
    step({{2, {520.0f, 410.0f}}}, true);
    if (taps.Tapped() || passes(2) || !taps.Holding()) {
        reason = "닿아 있는 탭 손가락을 다시 탭으로 셌거나 넘겼다";
        return false;
    }
    // 일시정지 버튼에서 닿은 손가락은 탭이 아니라 그대로 넘긴다
    step({{2, {520.0f, 410.0f}}, {3, {920.0f, 20.0f}}}, true);
    if (taps.Tapped() || !passes(3)) {
        reason = "일시정지 버튼에서 닿은 손가락을 탭으로 잡았다";
        return false;
    }
    // 탭 모드가 끝나도 탭한 손가락은 뗄 때까지 넘기지 않는다
    step({{2, {100.0f, 300.0f}}}, false);
    if (taps.Tapped() || passes(2) || !taps.Holding()) {
        reason = "탭 모드가 끝나자 탭한 손가락을 스틱·버튼에 넘겼다";
        return false;
    }
    step({}, false);
    if (taps.Holding()) {
        reason = "탭한 손가락을 뗐는데 잡고 있다";
        return false;
    }
    // 뗀 뒤 같은 id 로 다시 닿으면 새 손가락이다(안드로이드는 id 를 다시 쓴다)
    step({{2, {300.0f, 300.0f}}}, false);
    if (!passes(2)) {
        reason = "뗀 뒤 다시 닿은 손가락을 넘기지 않았다";
        return false;
    }
    step({}, true);
    step({{2, {300.0f, 300.0f}}}, true);
    if (!taps.Tapped() || passes(2)) {
        reason = "뗀 뒤 같은 id 로 다시 탭했는데 탭으로 잡지 않았다";
        return false;
    }
    taps.Reset();
    if (taps.Holding() || taps.Tapped()) {
        reason = "Reset 뒤에도 탭을 잡고 있다";
        return false;
    }
    return true;
}

// 틱 사이 여러 렌더 프레임의 탭은 놓치지 않고 쌓이며(자리는 마지막 탭) 틱이 받으면 지워진다
bool RunInputStateTapTest(std::string& reason) {
    framework::InputState pending;
    framework::InputState frame;
    frame.tapped = true;
    frame.tapX = 10.0f;
    frame.tapY = 20.0f;
    pending.Accumulate(frame);
    pending.Accumulate(framework::InputState{});
    if (!pending.tapped || pending.tapX != 10.0f || pending.tapY != 20.0f) {
        reason = "탭 없는 프레임이 쌓인 탭을 지웠다";
        return false;
    }
    frame.tapX = 30.0f;
    frame.tapY = 40.0f;
    pending.Accumulate(frame);
    if (pending.tapX != 30.0f || pending.tapY != 40.0f) {
        reason = "탭 자리가 마지막 탭이 아니다";
        return false;
    }
    pending.ConsumeEdges();
    if (pending.tapped) {
        reason = "틱이 받은 뒤에도 탭이 남았다";
        return false;
    }
    return true;
}

// 바인딩 표대로 읽은 InputState 가 키보드·마우스·패드 각각 표를 따르고, 끈 장치·없는 패드·묶지 않은 입력은 보지 않는지
bool RunInputBindingsReadTest(std::string& reason) {
    using framework::Button;
    using framework::Key;
    using framework::Mask;
    using framework::Mouse;
    using framework::Pad;
    using input_test::FakeDevices;
    using input_test::kHeld;
    using input_test::kPressed;
    using input_test::kReleased;

    framework::InputBindings table;
    table.left = {{Key::A}, {Pad::LeftFaceLeft}};
    table.right = {{Key::D}, {Pad::LeftFaceRight}};
    table.up = {{Key::W}, {Pad::LeftFaceUp}};
    table.down = {{Key::S}, {Pad::LeftFaceDown}};
    table.moveStick = framework::PadStick::Left;
    table[Button::Action] = {{Key::Space}, {Mouse::Left}, {Pad::RightFaceDown}};
    table[Button::Secondary] = {{Key::X}, {Mouse::Right}, {Pad::RightFaceRight}};
    table[Button::Pause] = {{Key::P, Key::Escape}, {}, {Pad::MiddleRight}};
    table[Button::Skill] = {{Key::E}};

    const float outside = framework::kPadStickDeadZone + 0.1f;
    const float inside = framework::kPadStickDeadZone * 0.8f;
    struct Case {
        const char* what;
        FakeDevices devices;
        bool keyboard = true;
        bool mouse = true;
        uint32_t down = 0;
        uint32_t pressed = 0;
        uint32_t released = 0;
        float moveX = 0.0f;
        float moveY = 0.0f;
    };
    const Case cases[] = {
        {"키보드 키 누름", {.keys = {{Key::Space, kPressed}}}, true, true, Mask(Button::Action), Mask(Button::Action)},
        {"목록의 두 번째 키", {.keys = {{Key::Escape, kPressed}}}, true, true, Mask(Button::Pause), Mask(Button::Pause)},
        {"키 뗌", {.keys = {{Key::X, kReleased}}}, true, true, 0, 0, Mask(Button::Secondary)},
        {"마지막 비트 버튼", {.keys = {{Key::E, kHeld}}}, true, true, Mask(Button::Skill)},
        {"묶지 않은 키", {.keys = {{Key::Q, kPressed}, {Key::M, kPressed}}}},
        {"키보드를 끄면 키를 보지 않는다", {.keys = {{Key::Space, kPressed}, {Key::A, kHeld}}}, false, true},
        {"마우스 왼쪽", {.mouse = {{Mouse::Left, kPressed}}}, true, true, Mask(Button::Action), Mask(Button::Action)},
        {"마우스 오른쪽 뗌", {.mouse = {{Mouse::Right, kReleased}}}, true, true, 0, 0, Mask(Button::Secondary)},
        {"묶지 않은 마우스 버튼", {.mouse = {{Mouse::Middle, kPressed}}}},
        {"마우스를 끄면 마우스를 보지 않는다", {.mouse = {{Mouse::Left, kPressed}}}, true, false},
        {"패드 버튼", {.padButtons = {{Pad::RightFaceRight, kPressed}}, .pad = true}, true, true, Mask(Button::Secondary),
         Mask(Button::Secondary)},
        {"키보드·마우스를 꺼도 패드는 읽는다", {.padButtons = {{Pad::MiddleRight, kPressed}}, .pad = true}, false, false,
         Mask(Button::Pause), Mask(Button::Pause)},
        {"패드가 없으면 패드를 보지 않는다",
         {.padButtons = {{Pad::RightFaceDown, kPressed}, {Pad::LeftFaceLeft, kHeld}}, .leftStick = {1.0f, 1.0f}}},
        {"방향 키", {.keys = {{Key::A, kHeld}, {Key::W, kHeld}}}, true, true, 0, 0, 0, -1.0f, -1.0f},
        {"같은 축 양쪽 키", {.keys = {{Key::A, kHeld}, {Key::D, kHeld}}}},
        {"키보드와 패드 방향은 따로 더하고 자르지 않는다",
         {.keys = {{Key::A, kHeld}}, .padButtons = {{Pad::LeftFaceLeft, kHeld}}, .pad = true}, true, true, 0, 0, 0, -2.0f},
        {"데드존 안 스틱", {.pad = true, .leftStick = {inside, -inside}}},
        {"데드존 밖 스틱", {.pad = true, .leftStick = {outside, -outside}}, true, true, 0, 0, 0, outside, -outside},
        {"이동 스틱이 아닌 스틱", {.pad = true, .rightStick = {1.0f, 1.0f}}},
    };
    for (const Case& c : cases) {
        const framework::InputState s = framework::ReadBindings(table, c.devices, c.keyboard, c.mouse);
        if (s.down != c.down || s.pressed != c.pressed || s.released != c.released) {
            reason = std::format("{}: down {:#x} pressed {:#x} released {:#x}, 기대 {:#x} {:#x} {:#x}", c.what, s.down, s.pressed, s.released,
                                 c.down, c.pressed, c.released);
            return false;
        }
        if (std::abs(s.moveX - c.moveX) > 1e-6f || std::abs(s.moveY - c.moveY) > 1e-6f) {
            reason = std::format("{}: 이동 ({}, {}), 기대 ({}, {})", c.what, s.moveX, s.moveY, c.moveX, c.moveY);
            return false;
        }
    }

    // 이동 스틱 자리는 표가 정한다
    const FakeDevices sticks{.pad = true, .leftStick = {outside, 0.0f}, .rightStick = {0.0f, outside}};
    framework::InputBindings noStick = table;
    noStick.moveStick = framework::PadStick::None;
    const framework::InputState none = framework::ReadBindings(noStick, sticks, true, true);
    if (none.moveX != 0.0f || none.moveY != 0.0f) {
        reason = "moveStick 이 None 인데 스틱을 읽었다";
        return false;
    }
    framework::InputBindings rightStick = table;
    rightStick.moveStick = framework::PadStick::Right;
    const framework::InputState right = framework::ReadBindings(rightStick, sticks, true, true);
    if (right.moveX != 0.0f || right.moveY != outside) {
        reason = std::format("오른쪽 스틱 표가 ({}, {}) 를 읽었다", right.moveX, right.moveY);
        return false;
    }
    return true;
}

// 빈 표는 모든 키·마우스 버튼·패드 버튼을 누르고 스틱을 끝까지 기울여도 아무 버튼도, 이동도 내지 않는다
bool RunInputBindingsEmptyTest(std::string& reason) {
    constexpr framework::ButtonEdges kAll{true, true, true};
    input_test::FakeDevices devices;
    devices.pad = true;
    devices.leftStick = {1.0f, 1.0f};
    devices.rightStick = {1.0f, 1.0f};
#define LOOM_TEST_PRESS_KEY(name, raylibName, value) devices.keys[framework::Key::name] = kAll;
#define LOOM_TEST_PRESS_MOUSE(name, raylibName, value) devices.mouse[framework::Mouse::name] = kAll;
#define LOOM_TEST_PRESS_PAD(name, raylibName, value) devices.padButtons[framework::Pad::name] = kAll;
    LOOM_INPUT_KEYS(LOOM_TEST_PRESS_KEY)
    LOOM_INPUT_MOUSE_BUTTONS(LOOM_TEST_PRESS_MOUSE)
    LOOM_INPUT_PAD_BUTTONS(LOOM_TEST_PRESS_PAD)
#undef LOOM_TEST_PRESS_KEY
#undef LOOM_TEST_PRESS_MOUSE
#undef LOOM_TEST_PRESS_PAD

    const framework::InputState s = framework::ReadBindings(framework::InputBindings{}, devices, true, true);
    if (s.down != 0 || s.pressed != 0 || s.released != 0 || s.moveX != 0.0f || s.moveY != 0.0f) {
        reason = std::format("빈 표가 입력을 냈다: down {:#x} pressed {:#x} released {:#x} 이동 ({}, {})", s.down, s.pressed, s.released,
                             s.moveX, s.moveY);
        return false;
    }
    return true;
}

}  // namespace

void RunFrameworkTests(int& passed, int& failed) {
    RunTest("Framework/object_table_spawn_find_despawn", RunObjectTableSpawnFindDespawnTest, passed, failed);
    RunTest("Framework/object_table_detach_script", RunObjectTableDetachScriptTest, passed, failed);
    RunTest("Framework/object_table_iteration_compact", RunObjectTableIterationAndCompactTest, passed, failed);
    RunTest("Framework/object_table_reload_clear", RunObjectTableReloadClearTest, passed, failed);
    RunTest("Framework/object_table_bind_helpers", RunObjectTableBindHelpersTest, passed, failed);
    RunTest("Framework/object_table_reentry", RunObjectTableReentryTest, passed, failed);
    RunTest("Framework/script_slot", RunScriptSlotTest, passed, failed);
    RunTest("Framework/choice_prompt", RunChoicePromptTest, passed, failed);
    RunTest("Framework/choice_prompt_and_slot_reentry", RunChoicePromptAndSlotReentryEdgeTest, passed, failed);
    RunTest("Framework/choice_prompt_answer_at", RunChoicePromptAnswerAtTest, passed, failed);
    RunTest("Framework/profiler_toggle", RunProfilerToggleTest, passed, failed);
    RunTest("Framework/profiler_tree", RunProfilerTreeTest, passed, failed);
    RunTest("Framework/profiler_unbalanced", RunProfilerUnbalancedTest, passed, failed);
    RunTest("Framework/profiler_counters_history", RunProfilerCountersHistoryTest, passed, failed);
    RunTest("Framework/profiler_scope", RunProfilerScopeTest, passed, failed);
    RunTest("Framework/append_silhouette", RunAppendSilhouetteTest, passed, failed);
    RunTest("Framework/fit_to_width", RunFitToWidthTest, passed, failed);
    RunTest("Framework/hot_reload", RunHotReloadTest, passed, failed);
    RunTest("Framework/graphics_baseline", RunGraphicsBaselineTest, passed, failed);
    RunTest("Framework/world_space", RunWorldSpaceTest, passed, failed);
    RunTest("Framework/hit_shapes", RunHitShapesTest, passed, failed);
    RunTest("Framework/options_text", RunOptionsTextTest, passed, failed);
    RunTest("Framework/game_options", RunGameOptionsTest, passed, failed);
    RunTest("Framework/options_menu", RunOptionsMenuTest, passed, failed);
    RunTest("Framework/screen_shake", RunScreenShakeTest, passed, failed);
    RunTest("Framework/touch_stick_axes", RunTouchStickAxesTest, passed, failed);
    RunTest("Framework/touch_stick_capture", RunTouchStickCaptureTest, passed, failed);
    RunTest("Framework/touch_taps", RunTouchTapsTest, passed, failed);
    RunTest("Framework/input_state_tap", RunInputStateTapTest, passed, failed);
    RunTest("Framework/input_bindings_read", RunInputBindingsReadTest, passed, failed);
    RunTest("Framework/input_bindings_empty", RunInputBindingsEmptyTest, passed, failed);
}
