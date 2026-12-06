// 2계층 프레임워크 헤드리스 테스트. framework::ObjectTable 의 수명·조회·순회를 게임과 무관한 작은 오브젝트로 확인한다

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include "Framework/ObjectTable.h"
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
static_assert(framework::TableObject<Mob>);
static_assert(framework::TableObject<InstanceOnly>);
static_assert(!framework::TableObject<NoInstance>);
static_assert(!framework::TableObject<WrongInstanceType>);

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
    framework::ObjectTable<Mob> mobs;
    std::vector<double> reports;
    std::vector<bool> tracked;
    std::vector<int64_t> hps;

    bool Init(std::string& reason) {
        loom::Host& host = runtime.Host();
        // exit 의 ReportX 는 HostSelf 번호로 지워지는 중인 자기를 찾아 x 를 남긴다
        framework::BindSelf(host, "ReportX", mobs, [this](const Mob& mob) { reports.push_back(mob.x); });
        framework::BindSelf(host, "IsTracked", mobs, [](const Mob&) -> bool { return true; });
        framework::BindObjectProperty(runtime, "Hp", mobs, [](const Mob& mob) -> int64_t { return mob.hp; });
        host.Bind("NoteTracked", [this](bool v) { tracked.push_back(v); });
        host.Bind("NoteHp", [this](int64_t v) { hps.push_back(v); });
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

std::vector<float> LiveXs(const framework::ObjectTable<Mob>& table) {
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
    framework::ObjectTable<Obj> table;
    bool foundInExit = false;
    framework::BindSelf(runtime.Host(), "CheckSelfInExit", table, [&](Obj& o) {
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

}  // namespace

void RunFrameworkTests(int& passed, int& failed) {
    RunTest("Framework/object_table_spawn_find_despawn", RunObjectTableSpawnFindDespawnTest, passed, failed);
    RunTest("Framework/object_table_detach_script", RunObjectTableDetachScriptTest, passed, failed);
    RunTest("Framework/object_table_iteration_compact", RunObjectTableIterationAndCompactTest, passed, failed);
    RunTest("Framework/object_table_reload_clear", RunObjectTableReloadClearTest, passed, failed);
    RunTest("Framework/object_table_bind_helpers", RunObjectTableBindHelpersTest, passed, failed);
    RunTest("Framework/object_table_reentry", RunObjectTableReentryTest, passed, failed);
}
