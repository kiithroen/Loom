// 호스트 바인딩·컴파일러·직렬화 등 코어 공개 API 테스트 묶음이다.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Embed/FixedLoop.h"
#include "Framework/Input.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Compiler.h"
#include "Loom/CompilerInternal.h"
#include "Loom/Debug.h"
#include "Loom/Host.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Disassembler.h"
#include "Loom/Builtins.h"
#include "Loom/Scheduler.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "TestSupport.h"

namespace {

struct CustomVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct CustomText {
    std::string value;
};

}  // namespace

namespace loom {

template <>
struct HostTypeTraits<CustomVec3> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Vec3;
    static CustomVec3 FromValue(const Value& v, const StringPool&) { return {v.vec3.x, v.vec3.y, v.vec3.z}; }
    static Value ToValue(const CustomVec3& v, StringPool&) { return Value::Vec3(v.x, v.y, v.z); }
};

template <>
struct HostTypeTraits<CustomText> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::String;
    static CustomText FromValue(const Value& v, const StringPool& s) { return {s.GetString(v.stringId)}; }
    static Value ToValue(const CustomText& v, StringPool& s) { return Value::String(s.InternDynamic(v.value)); }
};

}  // namespace loom

namespace {

bool TestHostAndSchedulerApi(std::string& reason) {
    loom::Host host;
    std::string recorded;
    host.Bind("EchoSelf", [&](loom::HostSelf self, std::string text) -> std::string {
        recorded = std::to_string(self.id) + ":" + text;
        return recorded;
    });
    host.Property("SelfId", [](loom::HostSelf self) -> int64_t { return self.id; });

    const char* source = R"(
script Guard {
    public int hp = 10;
    initial state Idle {
        enter {
            string r = EchoSelf("ok");
            if (SelfId != 0 || r != "0:ok") { }
        }
    }
    state Alert { }
}
)";
    loom::StringPool strings;
    loom::Parser parser(loom::Lex(source));
    auto program = parser.Program();
    if (!parser.Diagnostics().empty()) {
        reason = "파싱 실패";
        return false;
    }
    loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
    if (!compiled.module) {
        reason = "컴파일 실패";
        return false;
    }
    const loom::Module& mod = *compiled.module;
    if (mod.FindScript("Guard") != 0 || mod.FindScript("Missing") != -1) {
        reason = "Module::FindScript 불일치";
        return false;
    }
    if (mod.scripts[0].FindState("Idle") != 0 || mod.scripts[0].FindState("Alert") != 1 ||
        mod.scripts[0].FindState("None") != -1 || mod.scripts[0].FindField("hp") != 0 ||
        mod.scripts[0].FindField("mp") != -1) {
        reason = "ScriptInfo::FindState/FindField 불일치";
        return false;
    }

    loom::Scheduler scheduler(mod, host, strings);
    if (scheduler.SpawnScript("Missing") != -1) {
        reason = "없는 스크립트 SpawnScript 가 -1 이 아니다";
        return false;
    }
    int id = scheduler.SpawnScript("Guard");
    if (id != 0 || scheduler.ScriptNameOf(id) != "Guard" || scheduler.StateNameOf(id) != "Idle") {
        reason = "SpawnScript(name)/ScriptNameOf/StateNameOf 불일치";
        return false;
    }
    scheduler.Tick();
    if (recorded != "0:ok") {
        reason = "Host::Bind(HostSelf, std::string) 불일치: " + recorded;
        return false;
    }
    if (!scheduler.ScriptNameOf(-1).empty() || !scheduler.StateNameOf(-1).empty()) {
        reason = "범위 밖 인스턴스 이름이 비어 있지 않다";
        return false;
    }

    // SendEvent 결과 구분: Queued / Ignored / Error
    loom::SendResult ignored = scheduler.SendEvent(id, "UndeclaredEvent", {});
    if (ignored.status != loom::SendStatus::Ignored || !ignored.Ok() || !ignored.error.empty()) {
        reason = "선언하지 않은 이벤트가 Ignored 가 아니다";
        return false;
    }
    loom::SendResult missingInst = scheduler.SendEvent(99, "UndeclaredEvent", {});
    if (missingInst.status != loom::SendStatus::Error || missingInst.Ok() || missingInst.error.empty()) {
        reason = "없는 인스턴스 SendEvent 가 Error 가 아니다";
        return false;
    }

    // 256개 초과 호스트 함수(CALLHOST/CALLHOSTV 16비트 인덱스) 검증
    {
        loom::Host largeHost;
        for (int i = 0; i < 300; i++) {
            largeHost.Bind("Fn" + std::to_string(i), [i]() -> int64_t { return i; });
        }
        largeHost.Bind("OverFixed", [](int64_t a, int64_t b) -> int64_t { return a + b; });
        int64_t varSum = 0;
        largeHost.Add({
            "OverVar",
            {loom::HostType::Int},
            true,
            loom::HostType::Int,
            [&](loom::HostCall& call, std::string&) -> bool {
                int64_t s = 0;
                for (const loom::Value& v : call.args) {
                    s += v.integer;
                }
                varSum = s;
                call.result = loom::Value::Int(s);
                return true;
            },
        });
        largeHost.Property("OverProp", []() -> int64_t { return 77; });

        loom::StringPool largeStrings;
        loom::Parser p(loom::Lex("return OverFixed(OverProp, OverVar(1, 2, 3));"));
        auto prog = p.Program();
        if (!p.Diagnostics().empty()) {
            reason = "300+ 호스트 테스트 파싱 실패";
            return false;
        }
        loom::CompileResult cr = loom::CompileProgram(prog, largeStrings, largeHost);
        if (!cr.module) {
            reason = "300+ 호스트 테스트 컴파일 실패";
            return false;
        }
        loom::Track track(*cr.module, 0);
        if (track.Resume(largeHost, largeStrings) != loom::TrackState::Finished ||
            track.Result().integer != 83 || varSum != 6) {
            reason = "300+ 호스트 테스트 실행 결과 불일치";
            return false;
        }
    }
    return true;
}

static bool TestMultiFileCompilation(std::string& reason) {
    // 1. 선언 순서와 무관한 공용 함수 호출
    {
        loom::SourceUnit units[] = {
            {"caller.loom", "return AddAndDouble(2, 3);"},
            {"math.loom", "int AddAndDouble(int a, int b) { return (a + b) * 2; }"},
        };
        bool hadError = false;
        std::string out = loom::DumpRunUnits(units, &hadError);
        if (hadError || out != "반환 int 10\n") {
            reason = "공용 함수 호출 불일치: " + out;
            return false;
        }
    }

    // 2. 여러 파일의 스크립트 공존 및 이벤트 왕복
    {
        loom::SourceUnit units[] = {
            {"ping.loom", R"(
script Ping {
    int count = 0;
    initial state Idle {
        on Start(int target) {
            Send(target, "Echo", ObjectId);
        }
        on Reply(int from) {
            count = count + 1;
            Log("pong from {0} count={1}", from, count);
        }
    }
}
)"},
            {"pong.loom", R"(
script Pong {
    initial state Ready {
        on Echo(int from) {
            Send(from, "Reply", ObjectId);
        }
    }
}
)"},
            {"main.loom", R"(
Send(0, "Start", 1);
wait 3;
)"},
        };
        bool hadError = false;
        std::string out = loom::DumpRunUnits(units, &hadError);
        if (hadError || out != "pong from 1 count=1\n") {
            reason = "스크립트 이벤트 왕복 불일치: " + out;
            return false;
        }
    }

    // 3. 파일 간 중복 함수 이름 오류
    {
        loom::Host host;
        loom::StringPool strings;
        loom::SourceUnit units[] = {
            {"first.loom", "int Foo() { return 1; }"},
            {"second.loom", "int Foo() { return 2; }"},
        };
        loom::CompileResult res = loom::CompileUnits(units, strings, host);
        if (res.module || res.diagnostics.empty() || res.diagnostics[0].file != "second.loom") {
            reason = "중복 함수 파일명 불일치";
            return false;
        }
    }

    // 4. 파싱 오류 파일명과 줄 번호
    {
        loom::Host host;
        loom::StringPool strings;
        loom::SourceUnit units[] = {
            {"ok.loom", "int x = 1;"},
            {"broken.loom", "\nint y = ;"},
        };
        loom::CompileResult res = loom::CompileUnits(units, strings, host);
        if (res.module || res.diagnostics.empty() || res.diagnostics[0].file != "broken.loom" ||
            res.diagnostics[0].line != 2) {
            reason = "파싱 오류 파일명/줄 불일치";
            return false;
        }
    }

    // 5. 런타임 오류 및 스택 트레이스 파일명
    {
        loom::SourceUnit units[] = {
            {"a.loom", "int CallB() { return DivZero(0); }\nprint(CallB());"},
            {"b.loom", "int DivZero(int d) {\n    return 1 / d;\n}"},
        };
        bool hadError = false;
        std::string out = loom::DumpRunUnits(units, &hadError);
        if (!hadError || out.find("오류 b.loom:2:") == std::string::npos ||
            out.find("  DivZero b.loom:2:") == std::string::npos ||
            out.find("  CallB a.loom:1:") == std::string::npos) {
            reason = "런타임 스택 파일명 불일치: " + out;
            return false;
        }
    }

    // 6. 파일 경계 넘는 effect 검사
    {
        loom::Host host;
        loom::StringPool strings;
        loom::SourceUnit units[] = {
            {"helper.loom", "void WaitOne() { wait 1; }"},
            {"actor.loom", R"(
script Actor {
    initial state Idle {
        update {
            WaitOne();
        }
    }
}
)"},
        };
        loom::CompileResult res = loom::CompileUnits(units, strings, host);
        if (res.module || res.diagnostics.empty() || res.diagnostics[0].file != "actor.loom") {
            reason = "파일 경계 effect 검사 불일치";
            return false;
        }
    }

    // 7. 진단 정렬 순서: 앞 파일의 뒤 줄이 뒤 파일의 앞 줄보다 먼저 나온다
    {
        loom::Host host;
        loom::StringPool strings;
        loom::SourceUnit units[] = {
            {"a.loom", "\n\nint x = true;"},
            {"b.loom", "int y = false + 1;"},
        };
        loom::CompileResult res = loom::CompileUnits(units, strings, host);
        if (res.module || res.diagnostics.size() < 2 || res.diagnostics[0].file != "a.loom" ||
            res.diagnostics[1].file != "b.loom") {
            reason = "진단 파일 순서 정렬 불일치";
            return false;
        }
    }

    return true;
}

static bool TestValueTypeHostApi(std::string& reason) {
    static_assert(sizeof(loom::Value) == 24);
    loom::Host host;
    loom::Vec3 capturedPos{};
    loom::Quat capturedRot{};
    loom::Color capturedColor{};
    host.Bind("EchoVec3", [&](loom::Vec3 v) -> loom::Vec3 { return {v.x + 1.0f, v.y + 2.0f, v.z + 3.0f}; });
    host.Bind("EchoVec4", [](loom::Vec4 v) -> loom::Vec4 { return {v.x, v.y, v.z, v.w * 2.0f}; });
    host.Bind("EchoQuat", [](loom::Quat q) -> loom::Quat { return {-q.x, -q.y, -q.z, q.w}; });
    host.Bind("EchoColor", [](loom::Color c) -> loom::Color { return {c.r, c.g, c.b, c.a * 0.5f}; });
    host.Bind("Record3D", [&](loom::Vec3 p, loom::Quat r, loom::Color c) {
        capturedPos = p;
        capturedRot = r;
        capturedColor = c;
    });
    host.Property("DefaultTint", []() -> loom::Color { return {0.25f, 0.5f, 0.75f, 1.0f}; });

    const char* source = R"(
        script Unit3D {
            public vec3 _pos;
            public quat _rot;
            public color _tint;
            initial state Idle {
                enter {
                    vec3 p = EchoVec3(_pos);
                    vec4 v4 = EchoVec4(vec4(1, 2, 3, 4));
                    quat q = EchoQuat(_rot);
                    color c = EchoColor(_tint * DefaultTint);
                    Record3D(p + vec3(v4.w, 0, 0), q, c);
                }
            }
        }
    )";
    loom::Parser parser(loom::Lex(source));
    auto program = parser.Program();
    if (!parser.Diagnostics().empty()) {
        reason = "파싱 실패";
        return false;
    }
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
    if (!compiled.diagnostics.empty()) {
        reason = compiled.diagnostics[0].message;
        return false;
    }
    loom::Scheduler scheduler(*compiled.module, host, strings);
    std::vector<loom::FieldInit> fields = {{"_pos", loom::Value::Vec3(1.0f, 2.0f, 3.0f)},
                                           {"_rot", loom::Value::Quat(0.0f, 1.0f, 0.0f, 0.0f)},
                                           {"_tint", loom::Value::Color(0.8f, 0.4f, 0.2f, 1.0f)}};
    loom::SpawnResult spawned = scheduler.SpawnScript("Unit3D", fields);
    if (spawned.instance < 0) {
        reason = "SpawnScript 실패: " + spawned.error;
        return false;
    }
    scheduler.Tick();
    if (!(capturedPos == loom::Vec3{10.0f, 4.0f, 6.0f}) ||
        !(capturedRot == loom::Quat{0.0f, -1.0f, 0.0f, 0.0f}) ||
        !(capturedColor == loom::Color{0.2f, 0.2f, 0.15f, 0.5f})) {
        reason = "호스트 바인딩/SpawnScript 3D 값 타입 결과 불일치";
        return false;
    }
    return true;
}

static bool TestObjectMemberHostApi(std::string& reason) {
    // 1. 수신자 없는 objectMember 등록은 실패
    {
        loom::Host host;
        loom::HostFunction bad{"Bad", {}, false, loom::HostType::Int, {}};
        bad.objectMember = true;
        std::string err;
        if (host.Add(std::move(bad), &err) != -1 || err.empty()) {
            reason = "expected failure for objectMember without Object param";
            return false;
        }
    }
    // 2. 첫 인자가 Object가 아닌 objectMember 등록은 실패
    {
        loom::Host host;
        loom::HostFunction bad{"Bad", {loom::HostType::Int}, false, loom::HostType::Int, {}};
        bad.objectMember = true;
        std::string err;
        if (host.Add(std::move(bad), &err) != -1 || err.empty()) {
            reason = "expected failure for objectMember with non-Object first param";
            return false;
        }
    }
    // 3. 같은 이름의 전역 함수와 objectMember 는 공존 가능하고, 같은 objectMember 중복은 실패
    {
        loom::Host host;
        host.Bind("Id", []() -> int64_t { return 1; });
        host.ObjectProperty("Id", [](loom::ObjectHandle) -> int64_t { return 2; });
        if (host.IndexOf("Id") < 0 || host.IndexOfObjectMember("Id") < 0 ||
            host.IndexOf("Id") == host.IndexOfObjectMember("Id")) {
            reason = "global and objectMember should have distinct entries";
            return false;
        }
        std::string err;
        if (host.ObjectProperty("Id", [](loom::ObjectHandle) -> int64_t { return 3; }, &err) != -1 || err.empty()) {
            reason = "expected failure for duplicate objectMember";
            return false;
        }
    }
    // 4. 전역 함수와 objectMember 를 바꾼 호스트로 돌리면 CheckHost/Scheduler::Create 가 막는다
    {
        loom::Host hostA;
        hostA.Bind("Ping", [](loom::ObjectHandle) -> bool { return true; });
        loom::Host hostB;
        hostB.ObjectBind("Ping", [](loom::ObjectHandle) -> bool { return true; });

        loom::StringPool strings;
        loom::Parser parser(loom::Lex("bool ok = Ping(nil);\n"));
        auto program = parser.Program();
        loom::CompileResult compiled = loom::CompileProgram(program, strings, hostA);
        if (!compiled.module) {
            reason = "compile failed";
            return false;
        }
        std::string err;
        if (loom::CheckHost(*compiled.module, hostB, &err) || err.empty()) {
            reason = "expected CheckHost to reject global vs objectMember mismatch";
            return false;
        }
        err.clear();
        if (loom::Scheduler::Create(*compiled.module, hostB, strings, &err) != nullptr || err.empty()) {
            reason = "expected Scheduler::Create to reject global vs objectMember mismatch";
            return false;
        }
    }
    return true;
}

static bool TestHostEnum(std::string& reason) {
    enum class Mode : uint8_t { Idle = 0, Alert = 2, Dead = 5 };

    loom::Host host;
    std::string err;
    if (!host.Enum("Mode", {{"Idle", Mode::Idle}, {"Alert", Mode::Alert}, {"Dead", Mode::Dead}}, &err)) {
        reason = "Mode enum 등록 실패: " + err;
        return false;
    }

    // 잘못된 등록 거부 검증
    if (host.Enum("", {{"A", 0}}, &err) || err.empty()) {
        reason = "빈 이름 호스트 enum 이 거부되지 않았다";
        return false;
    }
    if (host.Enum("Empty", {}, &err) || err.empty()) {
        reason = "빈 멤버 호스트 enum 이 거부되지 않았다";
        return false;
    }
    if (host.Enum("Mode", {{"X", 0}}, &err) || err.empty()) {
        reason = "중복 이름 호스트 enum 이 거부되지 않았다";
        return false;
    }
    if (host.Enum("DupMem", {{"A", 0}, {"A", 1}}, &err) || err.empty()) {
        reason = "중복 멤버 호스트 enum 이 거부되지 않았다";
        return false;
    }
    host.Bind("Ping", []() { return int64_t{1}; });
    if (host.Enum("Ping", {{"One", 1}}, &err) || err.empty()) {
        reason = "호스트 함수와 겹치는 enum 이 거부되지 않았다";
        return false;
    }
    if (host.Bind("Mode", []() { return int64_t{1}; }, &err) >= 0 || err.empty()) {
        reason = "호스트 enum 과 겹치는 함수가 거부되지 않았다";
        return false;
    }

    // 스크립트에서 선언 없이 Mode.Idle, const 식, switch case 사용
    std::string source = R"(
const int ALERT_VAL = Mode.Alert;
script Probe {
    initial state S {
        enter {
            int m = Mode.Alert;
            switch (m) {
                case Mode.Idle: Log("10"); break;
                case Mode.Alert: Log("20"); break;
                case Mode.Dead: Log("30"); break;
                default: Log("-1"); break;
            }
        }
    }
}
)";
    std::vector<std::string> logs;
    host.Bind("Log", [&](std::string_view msg) { logs.emplace_back(msg); });
    loom::ScriptRuntime rt;
    rt.Host() = host;
    if (!rt.LoadSource(source, err)) {
        reason = "호스트 enum 사용 스크립트 컴파일 실패: " + err;
        return false;
    }
    rt.Scheduler()->SpawnScript("Probe", {});
    rt.Tick();
    if (logs.size() != 1 || logs[0] != "20") {
        reason = "호스트 enum switch 결과가 일치하지 않는다";
        return false;
    }

    // 중복 재선언 및 없는 멤버 접근은 컴파일 오류
    if (rt.LoadSource("enum Mode { A = 0 }", err)) {
        reason = "호스트 enum 과 같은 이름 재선언이 허용되었다";
        return false;
    }
    if (rt.LoadSource("int x = Mode.Missing;", err)) {
        reason = "호스트 enum 에 없는 멤버 접근이 허용되었다";
        return false;
    }
    return true;
}

// 호스트 함수의 인자·반환에 호스트 enum 타입을 적는 등록(이름 표기와 HostFunction 필드), 잘못된 등록의 거부,
// 그 자리의 컴파일 검사(정수·다른 enum 거부), 적지 않은 등록과 호출 규칙(Signature)이 그대로인 것을 본다
static bool TestHostEnumTypes(std::string& reason) {
    using loom::HostType;
    const auto noop = [](loom::HostCall&, std::string&) -> bool { return true; };
    auto entry = [&](std::string name, std::vector<HostType> params, std::optional<HostType> returns) {
        loom::HostFunction fn;
        fn.name = std::move(name);
        fn.params = std::move(params);
        fn.returns = returns;
        fn.callback = noop;
        return fn;
    };

    loom::Host host;
    std::string err;
    host.Enum("Side", {{"Left", 0}, {"Right", 1}});
    host.Enum("Shot", {{"Soft", 0}, {"Hard", 1}});

    int64_t guardSide = -1;
    int64_t fired = -1;
    bool ok = host.Bind("SetGuard(active, Side side)", [&guardSide](bool, int64_t side) { guardSide = side; }, &err) >= 0 &&
              host.Bind("Side Opposite(Side side)", [](int64_t side) -> int64_t { return 1 - side; }, &err) >= 0 &&
              host.Property("Side Facing", []() -> int64_t { return 1; }, &err) >= 0 &&
              host.ObjectBind("Side Turn(Side to, steps)",
                              [](loom::ObjectHandle, int64_t to, int64_t) -> int64_t { return to; }, &err) >= 0 &&
              host.ObjectProperty("Shot Loaded", [](loom::ObjectHandle) -> int64_t { return 1; }, &err) >= 0 &&
              host.BindWait("Side WaitAim(Side side)",
                            [](int64_t side) { return loom::WaitResult<int64_t>::Done(side); }, &err) >= 0 &&
              host.Bind("SetRaw(side)", [](int64_t) {}, &err) >= 0;
    // Add: 이름에 같은 표기를 적거나(가변 인자) 필드를 직접 채운다
    loom::HostFunction strongest = entry("Shot Strongest(Shot shots)", {HostType::Int}, HostType::Int);
    strongest.variadic = true;
    strongest.callback = [](loom::HostCall& call, std::string&) -> bool {
        int64_t best = 0;
        for (const loom::Value& shot : call.args) {
            best = std::max(best, shot.integer);
        }
        call.result = loom::Value::Int(best);
        return true;
    };
    loom::HostFunction fire = entry("Fire(shot, power)", {HostType::Int, HostType::Int}, std::nullopt);
    fire.paramEnums = {"Shot"};
    fire.callback = [&fired](loom::HostCall& call, std::string&) -> bool {
        fired = call.args[0].integer;
        return true;
    };
    ok = ok && host.Add(std::move(strongest), &err) >= 0 && host.Add(std::move(fire), &err) >= 0;
    if (!ok) {
        reason = "enum 타입을 적은 등록이 거부되었다: " + err;
        return false;
    }

    // 나눠 담은 꼴: paramEnums 는 비었거나 params 와 같은 길이이고 object 멤버는 받는 쪽 자리를 포함한다
    using Names = std::vector<std::string>;
    const loom::HostFunction* setGuard = host.Find("SetGuard");
    const loom::HostFunction* opposite = host.Find("Opposite");
    const loom::HostFunction* facing = host.Find("Facing");
    const loom::HostFunction* turn = host.FindObjectMember("Turn");
    const loom::HostFunction* loaded = host.FindObjectMember("Loaded");
    const loom::HostFunction* waitAim = host.Find("WaitAim");
    if (!setGuard || !opposite || !facing || !turn || !loaded || !waitAim || !host.Find("Strongest") || !host.Find("Fire")) {
        reason = "enum 타입을 적은 등록을 이름으로 찾지 못했다";
        return false;
    }
    if (setGuard->paramEnums != Names{"", "Side"} || !setGuard->returnEnum.empty() ||
        setGuard->paramNames != Names{"active", "side"} || opposite->paramEnums != Names{"Side"} ||
        opposite->returnEnum != "Side" || !facing->paramEnums.empty() || facing->returnEnum != "Side" ||
        !facing->property || turn->paramEnums != Names{"", "Side", ""} || turn->paramNames != Names{"to", "steps"} ||
        turn->returnEnum != "Side" || loaded->returnEnum != "Shot" || waitAim->paramEnums != Names{"Side"} ||
        waitAim->returnEnum != "Side" || host.Find("Strongest")->paramEnums != Names{"Shot"} ||
        host.Find("Fire")->paramEnums != Names{"Shot", ""} || !host.Find("SetRaw")->paramEnums.empty() ||
        !host.Find("SetRaw")->returnEnum.empty()) {
        reason = "등록 이름의 enum 타입을 paramEnums·returnEnum 으로 나누지 못했다";
        return false;
    }
    // 호출 규칙은 정수 그대로다
    if (host.Signature(host.IndexOf("SetGuard")) != "(bool, int)" || host.Signature(host.IndexOf("Opposite")) != "(int) -> int") {
        reason = "enum 타입이 호출 시그니처에 끼었다: " + host.Signature(host.IndexOf("Opposite"));
        return false;
    }

    // 잘못된 등록은 거부한다: 등록되지 않은 enum(기본 타입 이름, 나중에 등록할 enum 포함), Int 가 아닌 자리, 서로 다른 두 표기
    struct BadEntry {
        loom::HostFunction fn;
        const char* expected;
    };
    std::vector<BadEntry> bad;
    bad.push_back({entry("Aim(Nope side)", {HostType::Int}, std::nullopt), "등록된 호스트 enum 이 아니다('Nope'): Aim"});
    bad.push_back({entry("Aim(int side)", {HostType::Int}, std::nullopt), "등록된 호스트 enum 이 아니다('int'): Aim"});
    bad.push_back({entry("Aim(Late side)", {HostType::Int}, std::nullopt), "등록된 호스트 enum 이 아니다('Late'): Aim"});
    bad.push_back({entry("Nope Aim()", {}, HostType::Int), "등록된 호스트 enum 이 아니다('Nope'): Aim"});
    bad.push_back({entry("Side Shot Aim()", {}, HostType::Int), "등록된 호스트 enum 이 아니다('Side Shot'): Aim"});
    bad.push_back({entry("Aim(Side side)", {HostType::Float}, std::nullopt),
                   "enum 타입(Side)을 적은 인자는 Int 여야 한다(받은 타입: float): Aim"});
    bad.push_back({entry("Aim(Side side)", {HostType::Any}, std::nullopt),
                   "enum 타입(Side)을 적은 인자는 Int 여야 한다(받은 타입: 아무 값): Aim"});
    bad.push_back({entry("Side Aim()", {}, HostType::Bool), "enum 타입(Side)을 적은 반환은 Int 여야 한다(받은 타입: bool): Aim"});
    bad.push_back({entry("Side Aim()", {}, std::nullopt), "enum 타입(Side)을 적은 반환은 Int 여야 한다(받은 타입: 없음): Aim"});
    bad.push_back({entry("Side Aim", {}, HostType::String), "enum 타입(Side)을 적은 반환은 Int 여야 한다(받은 타입: string): Aim"});
    {
        loom::HostFunction twice = entry("Aim(Side side)", {HostType::Int}, std::nullopt);
        twice.paramEnums = {"Shot"};
        bad.push_back({std::move(twice), "enum 타입을 서로 다르게 두 번 적었다('Shot', 'Side'): Aim"});
        loom::HostFunction twiceReturn = entry("Side Aim()", {}, HostType::Int);
        twiceReturn.returnEnum = "Shot";
        bad.push_back({std::move(twiceReturn), "enum 타입을 서로 다르게 두 번 적었다('Shot', 'Side'): Aim"});
        loom::HostFunction tooMany = entry("Aim", {HostType::Int}, std::nullopt);
        tooMany.paramEnums = {"", "Side"};
        bad.push_back({std::move(tooMany), "enum 타입 수(2)가 인자 수(1)보다 많다: Aim"});
        // object 멤버의 받는 쪽 자리에는 적을 수 없다
        loom::HostFunction receiver = entry("Aim", {HostType::Object, HostType::Int}, std::nullopt);
        receiver.objectMember = true;
        receiver.paramEnums = {"Side"};
        bad.push_back({std::move(receiver), "enum 타입(Side)을 적은 인자는 Int 여야 한다(받은 타입: object): Aim"});
    }
    for (BadEntry& item : bad) {
        err.clear();
        if (host.Add(std::move(item.fn), &err) >= 0 || err != item.expected) {
            reason = std::string("잘못된 enum 타입 등록의 오류가 다르다: '") + err + "' (기대: " + item.expected + ")";
            return false;
        }
    }
    err.clear();
    if (host.Bind("Aim(Side side)", [](double) {}, &err) >= 0 || err.find("Int 여야 한다(받은 타입: float)") == std::string::npos) {
        reason = "Bind 가 Int 가 아닌 enum 타입 인자를 거부하지 않았다: " + err;
        return false;
    }
    if (host.Find("Aim") || host.FindObjectMember("Aim")) {
        reason = "거부한 등록이 호스트에 남았다";
        return false;
    }
    // 같은 표기를 두 곳에 같게 적은 것과, enum 을 먼저 등록한 뒤의 등록은 받는다
    {
        loom::HostFunction same = entry("Aim(Side side)", {HostType::Int}, std::nullopt);
        same.paramEnums = {"Side"};
        err.clear();
        if (host.Add(std::move(same), &err) < 0 || !host.Enum("Late", {{"A", 0}}, &err) ||
            host.Add(entry("AimLate(Late side)", {HostType::Int}, std::nullopt), &err) < 0) {
            reason = "올바른 enum 타입 등록이 거부되었다: " + err;
            return false;
        }
    }

    // 컴파일 검사. 스크립트가 선언한 enum 은 호스트 enum 타입 자리에 넘길 수 없다(다른 enum 이다)
    auto firstError = [&](const std::string& source) {
        loom::StringPool strings;
        const loom::CompileResult res = loom::CompileSource(source, strings, host);
        return res.module ? std::string() : res.diagnostics.empty() ? std::string("(진단 없음)") : res.diagnostics[0].message;
    };
    const std::string accepted = R"(
enum Mine { A, B }
SetGuard(true, Side.Right);
Side s = Opposite(Side.Left);
Side f = Facing;
int n = Opposite(s);
float x = Facing;
bool same = Opposite(s) == Side.Left && Facing != s;
Shot best = Strongest(Shot.Soft, Shot.Hard, Shot.Soft);
Fire(best, 3);
Fire(Shot.Hard, n);
Side aimed = WaitAim(Opposite(Facing));
SetRaw(1);
SetRaw(Side.Left);
SetRaw(Shot.Hard);
SetRaw(Mine.B);
script Probe {
    initial state S {
        enter {
            Side t = self.Turn(Side.Left, 2);
            Shot l = self.Loaded;
            bool hard = self.Loaded == Shot.Hard;
            switch (self.Turn(t, 1)) {
                case Side.Left: break;
                case Side.Right: break;
            }
        }
    }
}
)";
    if (const std::string msg = firstError(accepted); !msg.empty()) {
        reason = "enum 타입 호스트 함수를 올바르게 쓴 스크립트가 거부되었다: " + msg;
        return false;
    }
    const std::string inScript = "script P { initial state S { enter { ";
    const std::pair<std::string, const char*> rejected[] = {
        {"SetGuard(true, 1);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {"SetGuard(true, Shot.Hard);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: Shot)"},
        {"int n = 1; SetGuard(true, n);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {"enum Mine { A }\nSetGuard(true, Mine.A);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: Mine)"},
        {"SetGuard(true, Side.Left + 1);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {"bool b = Opposite(Side.Left) == Shot.Soft;", "비교할 수 없다: Side == Shot"},
        {"Shot s = Opposite(Side.Left);", "Shot 변수에 넣을 수 없는 값이다: Side"},
        {"bool b = Facing == Shot.Soft;", "비교할 수 없다: Side == Shot"},
        {"Shot s = Facing;", "Shot 변수에 넣을 수 없는 값이다: Side"},
        {"Strongest(Shot.Soft, Side.Left);", "인자 타입이 맞지 않는다(기대: Shot, 받은 값: Side)"},
        {"Strongest(Shot.Soft, Shot.Hard, 1);", "인자 타입이 맞지 않는다(기대: Shot, 받은 값: int)"},
        {"Fire(1, 3);", "인자 타입이 맞지 않는다(기대: Shot, 받은 값: int)"},
        {"Side a = WaitAim(1);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {"Shot a = WaitAim(Side.Left);", "Shot 변수에 넣을 수 없는 값이다: Side"},
        {inScript + "self.Turn(1, 2); } } }", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {inScript + "self.Turn(Shot.Soft, 2); } } }", "인자 타입이 맞지 않는다(기대: Side, 받은 값: Shot)"},
        {inScript + "Shot t = self.Turn(Side.Left, 2); } } }", "Shot 변수에 넣을 수 없는 값이다: Side"},
        {inScript + "bool b = self.Loaded == Side.Left; } } }", "비교할 수 없다: Shot == Side"},
        {inScript + "Side l = self.Loaded; } } }", "Side 변수에 넣을 수 없는 값이다: Shot"},
    };
    for (const auto& [source, expected] : rejected) {
        if (const std::string msg = firstError(source); msg != expected) {
            reason = "enum 타입 검사의 오류가 다르다: " + source + " → '" + msg + "' (기대: " + expected + ")";
            return false;
        }
    }

    // 넘어가는 값은 정수 그대로다
    loom::ScriptRuntime rt;
    rt.Host() = host;
    if (!rt.LoadSource("script Probe { initial state S { enter { SetGuard(true, Opposite(Side.Left)); "
                       "Fire(Strongest(Shot.Soft, Shot.Hard), 1); } } }",
                       err)) {
        reason = "enum 타입 호스트 함수를 부르는 스크립트 컴파일 실패: " + err;
        return false;
    }
    rt.Scheduler()->SpawnScript("Probe", {});
    rt.Tick();
    if (guardSide != 1 || fired != 1) {
        reason = std::format("enum 타입 인자·반환의 값이 다르다: guardSide {}, fired {}", guardSide, fired);
        return false;
    }

    // enum 타입을 적지 않은 호스트에서 컴파일한 모듈은 적은 호스트에서 그대로 돈다(반대도 같다). 호출 규칙이 같기 때문이다
    loom::Host plain;
    loom::Host typed;
    for (loom::Host* h : {&plain, &typed}) {
        h->Enum("Side", {{"Left", 0}, {"Right", 1}});
    }
    plain.Bind("Opposite(side)", [](int64_t side) -> int64_t { return 1 - side; });
    typed.Bind("Side Opposite(Side side)", [](int64_t side) -> int64_t { return 1 - side; });
    const std::string shared = "int n = Opposite(Side.Left);\n";
    for (const auto& [compileHost, runHost] : {std::pair{&plain, &typed}, std::pair{&typed, &plain}}) {
        loom::StringPool strings;
        const loom::CompileResult res = loom::CompileSource(shared, strings, *compileHost);
        err.clear();
        if (!res.module || !loom::CheckHost(*res.module, *runHost, &err)) {
            reason = "enum 타입 표기만 다른 호스트를 CheckHost 가 거부했다: " + err;
            return false;
        }
    }
    {
        // 적지 않은 호스트는 정수를 그대로 받는다
        loom::StringPool strings;
        if (!loom::CompileSource("int n = Opposite(1);\n", strings, plain).module ||
            loom::CompileSource("int n = Opposite(1);\n", strings, typed).module) {
            reason = "enum 타입을 적은 등록만 정수 인자를 거부해야 한다";
            return false;
        }
    }
    return true;
}

bool TestStringGc(std::string& reason) {
    loom::Host host;
    loom::StringPool strings;
    int seq = 0;
    std::string lastLog;
    host.Bind("MakeDyn", [&seq]() -> std::string { return std::format("dyn_{}", ++seq); });
    host.Bind("TakeStr", [&lastLog](std::string_view s) { lastLog = std::string(s); });

    const char* source = R"(
            script Box {
                string saved = "";
                initial state Idle {
                    on SetSaved(string s) { saved = s; }
                    on ReadSaved { TakeStr(saved); }
                }
            }
            string keep = MakeDyn();
            string temp = MakeDyn();
            temp = "pinned";
            wait 1;
            TakeStr(keep);
        )";
    loom::Parser parser(loom::Lex(source));
    auto program = parser.Program();
    if (!parser.Diagnostics().empty()) {
        reason = "파싱 실패";
        return false;
    }
    loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
    if (!compiled.module) {
        reason = "컴파일 실패";
        return false;
    }

    // 1. 상수는 회수되지 않고, 도달 가능한 동적 문자열만 남는다
    {
        loom::Scheduler sched(*compiled.module, host, strings);
        sched.SetGcThreshold(0);  // 수동 GC 검증
        int box = sched.SpawnScript("Box");
        int main = sched.Spawn(0);
        sched.Tick();  // 틱 0: keep=dyn_1, temp=dyn_2 -> temp="pinned", wait 1
        if (strings.DynamicCount() != 2) {
            reason = std::format("틱 0 후 DynamicCount 기대 2, 실제 {}", strings.DynamicCount());
            return false;
        }
        size_t freed = sched.CollectGarbage();
        if (freed != 1 || strings.DynamicCount() != 1) {
            reason = std::format("수동 GC 후 기대 freed=1/dyn=1, 실제 {}/{}", freed, strings.DynamicCount());
            return false;
        }
        // 2. 대기 중인 이벤트 인자 보존 확인
        loom::StringId evStr = strings.InternDynamic("event_arg");
        loom::Value evVal = loom::Value::String(evStr);
        sched.SendEvent(box, "SetSaved", std::span<const loom::Value>(&evVal, 1));
        sched.CollectGarbage();  // 큐에 있는 event_arg 는 살아있어야 함
        if (strings.DynamicCount() != 2) {
            reason = std::format("이벤트 큐 보존 실패: DynamicCount={}", strings.DynamicCount());
            return false;
        }
        sched.Tick();  // 틱 1: SetSaved 실행, main 끝남
        if (lastLog != "dyn_1") {
            reason = std::format("keep 복원 실패: {}", lastLog);
            return false;
        }
        sched.SendEvent(box, "ReadSaved", {});
        sched.Tick();
        if (lastLog != "event_arg") {
            reason = std::format("필드 저장 실패: {}", lastLog);
            return false;
        }
        // 3. Despawn 후 필드 문자열 회수
        sched.Despawn(box);
        sched.CollectGarbage();
        if (strings.DynamicCount() != 0) {
            reason = std::format("Despawn 후 회수 실패: DynamicCount={}", strings.DynamicCount());
            return false;
        }
        (void)main;
    }

    // 4. 임계치 기반 자동 GC 확인
    {
        loom::Scheduler sched(*compiled.module, host, strings);
        sched.SetGcThreshold(3);
        for (int i = 0; i < 6; i++) {
            strings.InternDynamic(std::format("auto_{}", i));
        }
        sched.Tick();
        if (strings.DynamicCount() != 0) {
            reason = std::format("자동 GC 실패: DynamicCount={}", strings.DynamicCount());
            return false;
        }
    }

    // 5. Spawn 으로 띄워 끝난 트랙의 결과 문자열은 GC 뒤에도 At(id) 로 읽힌다
    {
        loom::CompileResult ret = loom::CompileSource("return MakeDyn();", strings, host);
        if (!ret.module) {
            reason = "결과 반환 프로그램 컴파일 실패";
            return false;
        }
        loom::Scheduler sched(*ret.module, host, strings);
        sched.SetGcThreshold(0);
        int id = sched.Spawn(0);
        sched.Tick();
        const loom::Value& result = sched.At(id).Result();
        std::string expected(strings.Get(result.stringId));
        sched.CollectGarbage();
        strings.InternDynamic("filler");  // 회수된 칸이 있으면 이 문자열이 그 칸을 다시 쓴다
        if (!strings.IsValid(result.stringId) || strings.Get(result.stringId) != expected) {
            reason = std::format("끝난 트랙의 결과 문자열이 회수되었다: 기대 {}", expected);
            return false;
        }
    }

    // 6. 틱 도중(호스트 함수 안)에 부른 GC 는 틱 끝으로 미룬다. 도는 update 의 지역 문자열이 그 자리에서 회수되지 않는다
    {
        loom::Host tickHost;
        loom::StringPool tickStrings;
        loom::Scheduler* active = nullptr;
        int tickSeq = 0;
        size_t inTickFreed = 99;
        std::string seen;
        tickHost.Bind("MakeDyn", [&tickSeq]() -> std::string { return std::format("tick_{}", ++tickSeq); });
        tickHost.Bind("Collect", [&]() { inTickFreed = active->CollectGarbage(); });
        tickHost.Bind("TakeStr", [&seen](std::string_view s) { seen = std::string(s); });
        loom::CompileResult upd = loom::CompileSource(R"(
                script U {
                    initial state A {
                        update {
                            string s = MakeDyn();
                            Collect();
                            TakeStr(s);
                        }
                    }
                }
            )", tickStrings, tickHost);
        if (!upd.module) {
            reason = "틱 도중 GC 프로그램 컴파일 실패";
            return false;
        }
        loom::Scheduler sched(*upd.module, tickHost, tickStrings);
        active = &sched;
        sched.SetGcThreshold(0);
        sched.SpawnScript("U");
        sched.Tick();  // 들어온 틱에는 update 가 돌지 않는다
        sched.Tick();
        if (inTickFreed != 0 || seen != "tick_1") {
            reason = std::format("틱 도중 GC 가 미뤄지지 않았다: freed={}, 읽은 값={}", inTickFreed, seen);
            return false;
        }
        if (tickStrings.DynamicCount() != 0 || sched.LastTickStats().gcFreedStrings != 1) {
            reason = std::format("미룬 GC 가 틱 끝에 돌지 않았다: DynamicCount={}", tickStrings.DynamicCount());
            return false;
        }
    }
    return true;
}

bool TestBytecodeSerialization(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    std::string logOut;
    host.Bind("Record", [&](std::string_view msg) { logOut += std::string(msg) + "\n"; });

    const char* source = R"(
int MulAdd(int a, int b) {
    return a * b + 1;
}

const string[] TAGS = { "alpha", "beta" };
script Bot {
    string label = "init";
    vec3 offset = vec3(1, 2, 3);
    quat rot = quat(0, 0, 0, 1);
    color tint = color(0.5, 0.25, 0.75, 1.0);
    signal Ready;

    initial state Idle {
        enter {
            Record(label + ":" + ToString(MulAdd(3, 4)) + ":" + TAGS[1]);
            emit Ready;
        }
        on Ping(string tag) {
            Record("ping:" + tag);
            go Done;
        }
    }
    state Done {
        enter {
            Record("done");
        }
    }
}
)";
    loom::StringPool compileStrings;
    loom::CompileResult compiled = loom::CompileSource(source, compileStrings, host);
    if (!compiled.module) {
        reason = "직렬화 테스트 컴파일 실패";
        return false;
    }
    std::string origDis = loom::Disassemble(*compiled.module, compileStrings);
    std::vector<uint8_t> bytes = loom::SerializeModule(*compiled.module, compileStrings);

    // 새 StringPool 로 역직렬화
    loom::StringPool runtimeStrings;
    loom::DeserializeResult loaded = loom::DeserializeModule(bytes, runtimeStrings);
    if (!loaded.Ok()) {
        reason = "역직렬화 실패: " + loaded.error;
        return false;
    }
    std::string loadedDis = loom::Disassemble(*loaded.module, runtimeStrings);
    if (origDis != loadedDis) {
        reason = "직렬화 전후 디스어셈블 불일치";
        return false;
    }

    // 역직렬화된 모듈 실행
    loom::Scheduler sched(*loaded.module, host, runtimeStrings);
    int id = sched.SpawnScript("Bot");
    sched.Tick();
    loom::Value arg = loom::Value::String(runtimeStrings.Intern("ok"));
    sched.SendEvent(id, "Ping", std::span<const loom::Value>(&arg, 1));
    sched.Tick();
    if (logOut != "init:13:beta\nping:ok\ndone\n") {
        reason = "역직렬화 모듈 실행 결과 불일치: " + logOut;
        return false;
    }

    // 손상된 바이트코드 거부 검증
    std::vector<uint8_t> badMagic = bytes;
    badMagic[0] = 'X';
    if (loom::DeserializeModule(badMagic, runtimeStrings).Ok()) {
        reason = "잘못된 매직을 거부하지 않았다";
        return false;
    }
    std::vector<uint8_t> badVersion = bytes;
    badVersion[4] = 99;
    if (loom::DeserializeModule(badVersion, runtimeStrings).Ok()) {
        reason = "잘못된 버전을 거부하지 않았다";
        return false;
    }
    // 이벤트 인자의 enum 타입이 없던 옛 형식(버전 5)은 enum 타입을 빈 값으로 채우지 않고 거부한다
    std::vector<uint8_t> oldVersion = bytes;
    std::fill(oldVersion.begin() + 4, oldVersion.begin() + 8, uint8_t{0});
    oldVersion[4] = 5;
    if (loom::DeserializeModule(oldVersion, runtimeStrings).Ok()) {
        reason = "옛 바이트코드 버전(5)을 거부하지 않았다";
        return false;
    }
    std::vector<uint8_t> truncated(bytes.begin(), bytes.begin() + bytes.size() / 2);
    if (loom::DeserializeModule(truncated, runtimeStrings).Ok()) {
        reason = "잘린 바이트코드를 거부하지 않았다";
        return false;
    }
    // 문자열 개수(매직·버전 뒤 8번 바이트)가 남은 바이트보다 크면 거부한다
    std::vector<uint8_t> hugeCount = bytes;
    std::fill(hugeCount.begin() + 8, hugeCount.begin() + 12, uint8_t{0xFF});
    if (loom::DeserializeModule(hugeCount, runtimeStrings).Ok()) {
        reason = "터무니없는 개수를 거부하지 않았다";
        return false;
    }
    // 형식은 맞지만 번호가 범위를 벗어난 모듈은 검증에서 거부한다
    auto expectRejected = [&](const char* what, auto mutate) {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, runtimeStrings);
        mutate(*copy.module);
        std::vector<uint8_t> broken = loom::SerializeModule(*copy.module, runtimeStrings);
        if (loom::DeserializeModule(broken, runtimeStrings).Ok()) {
            reason = std::string(what) + " 를 거부하지 않았다";
            return false;
        }
        return true;
    };
    if (!expectRejected("범위 밖 상수 번호", [](loom::Module& m) {
            m.functions[0]->code.insert(m.functions[0]->code.begin(), loom::EncodeABx(loom::Op::LoadK, 0, 9999));
            m.functions[0]->positions.insert(m.functions[0]->positions.begin(), m.functions[0]->positions[0]);
        }) ||
        !expectRejected("범위 밖 레지스터", [](loom::Module& m) {
            m.functions[0]->code.insert(m.functions[0]->code.begin(), loom::EncodeABC(loom::Op::Move, 255, 0, 0));
            m.functions[0]->positions.insert(m.functions[0]->positions.begin(), m.functions[0]->positions[0]);
        }) ||
        !expectRejected("범위 밖 점프", [](loom::Module& m) {
            m.functions[0]->code.insert(m.functions[0]->code.begin(), loom::EncodeAsBx(loom::Op::Jmp, 0, 30000));
            m.functions[0]->positions.insert(m.functions[0]->positions.begin(), m.functions[0]->positions[0]);
        }) ||
        !expectRejected("CALLHOSTV 인자 수 워드로 떨어지는 점프", [](loom::Module& m) {
            auto& fn = *m.functions[0];
            fn.code.insert(fn.code.begin(), {loom::EncodeAsBx(loom::Op::Jmp, 0, 1),
                                             loom::EncodeABx(loom::Op::CallHostV, 0, 0), loom::Instruction{0}});
            fn.positions.insert(fn.positions.begin(), 3, fn.positions[0]);
        }) ||
        !expectRejected("없는 핸들러 번호", [](loom::Module& m) { m.scripts[0].states[0].enter = 9999; }) ||
        !expectRejected("없는 처음 상태", [](loom::Module& m) { m.scripts[0].initial = 7; })) {
        return false;
    }
    // 거부한 입력의 문자열은 풀에 남지 않는다
    {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, runtimeStrings);
        copy.module->scripts[0].initial = 7;
        std::vector<uint8_t> broken = loom::SerializeModule(*copy.module, runtimeStrings);
        loom::StringPool fresh;
        if (loom::DeserializeModule(broken, fresh).Ok() || fresh.TotalCount() != 0) {
            reason = std::format("거부한 바이트코드의 문자열이 풀에 남았다: {}개", fresh.TotalCount());
            return false;
        }
    }
    // CALLHOST 의 인자 레지스터 범위는 호스트를 알아야 볼 수 있어 CheckHost 가 막는다
    {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, runtimeStrings);
        auto& fn = *copy.module->functions[0];
        const int minIndex = host.IndexOf("Min");  // 인자 2개
        fn.code.insert(fn.code.begin(), loom::EncodeABx(loom::Op::CallHost, fn.maxRegisters - 1, minIndex));
        fn.positions.insert(fn.positions.begin(), fn.positions[0]);
        std::string err;
        if (minIndex < 0 || loom::CheckHost(*copy.module, host, &err)) {
            reason = "레지스터 밖의 인자를 넘기는 CALLHOST 를 CheckHost 가 거부하지 않았다";
            return false;
        }
    }
    // 이름과 순서가 같아도 인자·반환 타입이 다른 호스트로는 돌리지 않는다
    {
        loom::Host other;
        loom::AddStandardLibrary(other);
        other.Bind("Record", [](int64_t) {});
        std::string err;
        if (loom::CheckHost(*loaded.module, other, &err) || err.find("Record") == std::string::npos ||
            loom::Scheduler::Create(*loaded.module, other, runtimeStrings)) {
            reason = "시그니처가 다른 호스트를 CheckHost 가 거부하지 않았다: " + err;
            return false;
        }
    }
    // 이벤트 인자로 유효하지 않은 문자열 번호를 넘기면 쌓지 않고 거부한다
    {
        loom::Value badArg = loom::Value::String(loom::StringId{0xFFFFFF});
        if (sched.SendEvent(id, "Ping", std::span<const loom::Value>(&badArg, 1)).status != loom::SendStatus::Error) {
            reason = "유효하지 않은 문자열 인자를 SendEvent 가 거부하지 않았다";
            return false;
        }
    }
    return true;
}

// 번호는 범위 안이지만 함수 종류·스크립트·멈출 수 없는 자리가 맞지 않는 모듈을 역직렬화 검증이 거부하는지 본다.
// 사례마다 정상 모듈의 사본 하나를 고쳐 직렬화하고, 그 검사의 오류 메시지로 거부하는지 확인한다
bool TestBytecodeValidation(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    host.Bind("Record", [](std::string_view) {});
    const int waitBeat = host.BindWait("WaitBeat", []() -> loom::WaitResult<> { return loom::WaitResult<>::Done(); });
    const int waitTurn =
        host.ObjectBindWait("WaitTurn", [](loom::ObjectHandle) -> loom::WaitResult<> { return loom::WaitResult<>::Done(); });

    const char* source = R"(
void Deep() {
    Mid();
}
void Mid() {
    Nap();
}
void Nap() {
    wait 1;
}
int Twice(int x) {
    return x * 2;
}

script Bot {
    public int hp = 3;
    signal Ready;
    public void Hurt() {
        hp -= 1;
    }
    public void Leave() {
        go Done;
    }
    on Hit(int damage) {
        hp -= damage;
    }
    update {
        if (hp <= 0 && state != Done) {
            go Done;
        }
    }
    initial state Idle {
        enter {
            defer Record("defer");
            track {
                wait 1;
                Record("track");
            }
            watch (hp <= 0) {
                Nap();
            } else {
                Record("cut");
            }
            emit Ready;
            Hurt();
        }
        exit {
            Record("exit");
        }
    }
    state Done {
        enter {
            Record("done");
        }
    }
}

script Other {
    int a = 1;
    int b = 2;
    initial state Only {
        enter {
            Record("other");
        }
    }
}

defer Record("main defer");
track {
    wait 1;
}
watch (false) {
    wait 1;
}
Record(ToString(Twice(2)));
)";
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host);
    if (!compiled.module) {
        reason = "검증 테스트 컴파일 실패";
        return false;
    }
    const std::vector<uint8_t> bytes = loom::SerializeModule(*compiled.module, strings);
    loom::DeserializeResult original = loom::DeserializeModule(bytes, strings);
    if (!original.Ok()) {
        reason = "정상 모듈을 거부했다: " + original.error;
        return false;
    }

    const loom::Module& m = *original.module;
    auto find = [&m](auto pred) {
        for (size_t f = 0; f < m.functions.size(); f++) {
            if (pred(*m.functions[f])) {
                return static_cast<int>(f);
            }
        }
        return -1;
    };
    auto named = [&](std::string_view name) { return find([name](const loom::Proto& p) { return p.name == name; }); };
    auto ofKind = [&](loom::ProtoKind kind, int script) {
        return find([kind, script](const loom::Proto& p) { return p.kind == kind && p.script == script; });
    };
    const int bot = m.FindScript("Bot");
    const int mainDefer = ofKind(loom::ProtoKind::Defer, -1);
    const int other = m.FindScript("Other");
    const int done = bot < 0 ? -1 : m.scripts[bot].FindState("Done");
    const int deep = named("Deep");
    const int nap = named("Nap");
    const int twice = named("Twice");
    const int hurt = named("Bot.Hurt");
    const int leave = named("Bot.Leave");
    const int updateHandler = named("Bot.update");
    const int exitHandler = named("Bot.Idle.exit");
    const int doneEnter = named("Bot.Done.enter");
    const int mainTrack = ofKind(loom::ProtoKind::Track, -1);
    const int botTrack = ofKind(loom::ProtoKind::Track, bot);
    const int botCondition = ofKind(loom::ProtoKind::Condition, bot);
    const int botDefer = ofKind(loom::ProtoKind::Defer, bot);
    for (int index : {bot, other, done, deep, nap, twice, hurt, leave, updateHandler, exitHandler, doneEnter, mainTrack, botTrack,
                      botCondition, botDefer, waitBeat, waitTurn}) {
        if (index < 0) {
            reason = "검증 테스트의 함수·스크립트를 찾지 못했다";
            return false;
        }
    }

    // 함수에서 처음 나오는 op 명령(CALLHOSTV 의 인자 수 워드는 건너뛴다)
    auto findOp = [](loom::Proto& p, loom::Op op) -> loom::Instruction& {
        static loom::Instruction none = 0;
        for (size_t pc = 0; pc < p.code.size(); pc++) {
            loom::Op at = loom::GetOp(p.code[pc]);
            if (at == op) {
                return p.code[pc];
            }
            if (at == loom::Op::CallHostV) {
                pc++;
            }
        }
        return none;
    };
    auto retarget = [&](loom::Proto& p, loom::Op op, int bx) {
        loom::Instruction& i = findOp(p, op);
        i = loom::EncodeABx(op, loom::GetA(i), bx);
    };
    // 맨 앞에 명령 하나를 넣는다. 점프 거리는 상대라 그대로 맞는다
    auto prepend = [](loom::Proto& p, loom::Instruction i) {
        p.code.insert(p.code.begin(), i);
        p.positions.insert(p.positions.begin(), p.positions[0]);
    };

    std::vector<std::string> misses;
    auto expectRejected = [&](const char* what, std::string_view needle, auto mutate) {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, strings);
        mutate(*copy.module);
        std::vector<uint8_t> broken = loom::SerializeModule(*copy.module, strings);
        loom::DeserializeResult result = loom::DeserializeModule(broken, strings);
        if (result.Ok()) {
            misses.push_back(std::format("{}: 거부하지 않았다", what));
        } else if (result.error.find(needle) == std::string::npos) {
            misses.push_back(std::format("{}: 다른 까닭으로 거부했다({})", what, result.error));
        }
    };
    using loom::EncodeABC;
    using loom::EncodeABx;
    using loom::Op;
    using loom::ProtoKind;

    // 불리는 함수의 종류
    expectRejected("CALL 이 트랙 블록을 부른다", "함수 종류",
                   [&](loom::Module& c) { retarget(*c.functions[0], Op::Call, mainTrack); });
    expectRejected("TRACK 이 일반 함수를 띄운다", "함수 종류",
                   [&](loom::Module& c) { retarget(*c.functions[0], Op::Track, twice); });
    expectRejected("WATCH 가 일반 함수를 조건으로 건다", "함수 종류",
                   [&](loom::Module& c) { retarget(*c.functions[0], Op::Watch, twice); });
    expectRejected("DEFER 가 일반 함수를 건다", "함수 종류",
                   [&](loom::Module& c) { retarget(*c.functions[0], Op::Defer, twice); });

    // 스크립트 일치
    expectRejected("main 이 스크립트의 함수를 부른다", "다른 스크립트의 함수",
                   [&](loom::Module& c) { retarget(*c.functions[0], Op::Call, hurt); });
    expectRejected("다른 스크립트의 트랙 블록을 띄운다", "다른 스크립트의 함수",
                   [&](loom::Module& c) { c.functions[botTrack]->script = other; });
    expectRejected("다른 스크립트의 watch 조건을 건다", "다른 스크립트의 함수",
                   [&](loom::Module& c) { c.functions[botCondition]->script = other; });
    expectRejected("다른 스크립트의 defer 본문을 건다", "다른 스크립트의 함수",
                   [&](loom::Module& c) { c.functions[botDefer]->script = other; });

    // 상태의 핸들러와 main
    expectRejected("다른 스크립트의 핸들러를 가리키는 상태", "핸들러가 아닌",
                   [&](loom::Module& c) { c.scripts[other].states[0].enter = doneEnter; });
    expectRejected("일반 함수를 가리키는 상태", "핸들러가 아닌",
                   [&](loom::Module& c) { c.scripts[bot].states[done].enter = nap; });
    expectRejected("이벤트와 인자 수가 다른 on 핸들러", "인자 수",
                   [&](loom::Module& c) { c.scripts[bot].events[0].params.push_back(loom::ValueType::Int); });
    expectRejected("enum 타입 이름을 단 float 이벤트 인자", "enum 타입 인자가 int 가 아니다", [&](loom::Module& c) {
        c.scripts[bot].events[0].params.push_back(loom::ValueType::Float);
        c.scripts[bot].events[0].paramEnums.push_back("Side");
    });
    expectRejected("스크립트에 속한 main", "main", [&](loom::Module& c) { c.functions[0]->script = bot; });
    expectRejected("핸들러 종류인 main", "main", [&](loom::Module& c) { c.functions[0]->kind = ProtoKind::Handler; });

    // 멈출 수 없는 자리
    expectRejected("update 의 WAIT", "멈출 수 없는 자리(update)",
                   [&](loom::Module& c) { prepend(*c.functions[updateHandler], EncodeABC(Op::Wait, 0, 0, 0)); });
    expectRejected("exit 의 JOIN", "멈출 수 없는 자리(exit)",
                   [&](loom::Module& c) { prepend(*c.functions[exitHandler], EncodeABC(Op::Join, 0, 0, 0)); });
    expectRejected("exit 의 GO", "go 할 수 없는 자리(exit)",
                   [&](loom::Module& c) { prepend(*c.functions[exitHandler], EncodeABx(Op::Go, 0, done)); });
    expectRejected("watch 조건의 TRACK", "멈출 수 없는 자리(watch 조건)",
                   [&](loom::Module& c) { prepend(*c.functions[botCondition], EncodeABx(Op::Track, 0, botTrack)); });
    expectRejected("defer 의 WAITS", "멈출 수 없는 자리(defer)",
                   [&](loom::Module& c) { prepend(*c.functions[botDefer], EncodeABx(Op::WaitSignal, 0, 0)); });
    expectRejected("defer 의 GO", "go 할 수 없는 자리(defer)",
                   [&](loom::Module& c) { prepend(*c.functions[botDefer], EncodeABx(Op::Go, 0, done)); });
    expectRejected("update 가 멈추는 함수를 부른다", "Deep → Mid → Nap → WAIT",
                   [&](loom::Module& c) { prepend(*c.functions[updateHandler], EncodeABx(Op::Call, 0, deep)); });
    expectRejected("exit 가 go 하는 함수를 부른다", "Bot.Leave → GO",
                   [&](loom::Module& c) { prepend(*c.functions[exitHandler], EncodeABx(Op::Call, 0, leave)); });
    expectRejected("update 의 멈추는 호스트 함수", "WaitBeat",
                   [&](loom::Module& c) { prepend(*c.functions[updateHandler], EncodeABx(Op::CallHost, 0, waitBeat)); });
    expectRejected("exit 의 멈추는 object 호스트 함수", "object.WaitTurn",
                   [&](loom::Module& c) { prepend(*c.functions[exitHandler], EncodeABx(Op::CallHost, 0, waitTurn)); });
    expectRejected("걸린 watch 없이 UNWATCH", "걸린 watch 없이 UNWATCH 했다",
                   [&](loom::Module& c) { prepend(*c.functions[0], EncodeABC(Op::Unwatch, 0, 0, 0)); });
    expectRejected("건 defer 보다 많은 UNDEFER", "이 블록에서 건 defer 보다 많이 푼다",
                   [&](loom::Module& c) { prepend(*c.functions[0], EncodeABC(Op::Undefer, 1, 0, 0)); });
    expectRejected("watch 안에서 바깥 defer 해제", "이 블록에서 건 defer 보다 많이 푼다", [&](loom::Module& c) {
        loom::Proto& mainFn = *c.functions[0];
        for (size_t pc = 0; pc + 2 < mainFn.code.size(); pc++) {
            if (loom::GetOp(mainFn.code[pc]) == Op::Watch) {
                mainFn.code.insert(mainFn.code.begin() + pc + 2, EncodeABC(Op::Undefer, 1, 0, 0));
                mainFn.positions.insert(mainFn.positions.begin() + pc + 2, mainFn.positions[pc]);
                // WATCH 바로 뒤 JMP 의 거리를 1 늘린다
                loom::Instruction& jmp = mainFn.code[pc + 1];
                jmp = EncodeAsBx(Op::Jmp, 0, loom::GetSBx(jmp) + 1);
                break;
            }
        }
    });
    expectRejected("watch 안 defer 미해제 UNWATCH", "watch 블록의 defer 가 풀리지 않은 채 UNWATCH 했다",
                   [&](loom::Module& c) {
                       loom::Proto& mainFn = *c.functions[0];
                       for (size_t pc = 0; pc + 2 < mainFn.code.size(); pc++) {
                           if (loom::GetOp(mainFn.code[pc]) == Op::Watch) {
                               mainFn.code.insert(mainFn.code.begin() + pc + 2,
                                                  EncodeABx(Op::Defer, 0, mainDefer));
                               mainFn.positions.insert(mainFn.positions.begin() + pc + 2, mainFn.positions[pc]);
                               loom::Instruction& jmp = mainFn.code[pc + 1];
                               jmp = EncodeAsBx(Op::Jmp, 0, loom::GetSBx(jmp) + 1);
                               break;
                           }
                       }
                   });
    expectRejected("CALLHOSTV 인자 수 워드로 끝나는 함수", "RETURN 으로 끝나지 않는다", [&](loom::Module& c) {
        // 인자 수 워드의 값이 RETURN 명령과 같아도 명령으로 보지 않는다
        loom::Proto& fn = *c.functions[twice];
        loom::SourcePos pos = fn.positions[0];
        fn.code = {EncodeABx(Op::CallHostV, 0, 0), EncodeABC(Op::Return, 0, 0, 0)};
        fn.positions.assign(fn.code.size(), pos);
        fn.maxRegisters = loom::kMaxRegisters - 1;
    });
    expectRejected("enter 를 가진 모든 상태 칸", "모든 상태에 붙는 칸이 enter·exit 를 가진다",
                   [&](loom::Module& c) { c.scripts[bot].any.enter = doneEnter; });
    // watch 를 depth 단 겹친 함수: 바깥 watch 부터 WATCH·JMP 를 놓고, 안쪽부터 UNWATCH 한다. 끊기면 자기 UNWATCH 뒤로 간다
    auto nestWatches = [&](loom::Module& c, int depth) {
        loom::Instruction watch = findOp(*c.functions[0], Op::Watch);
        loom::Proto& fn = *c.functions[twice];
        loom::SourcePos pos = fn.positions[0];
        fn.code.clear();
        for (int k = 0; k < depth; k++) {
            int jmpPc = 2 * k + 1;
            int cutPc = 2 * depth + (depth - k);
            fn.code.push_back(watch);
            fn.code.push_back(loom::EncodeAsBx(Op::Jmp, 0, cutPc - (jmpPc + 1)));
        }
        for (int k = 0; k < depth; k++) {
            fn.code.push_back(EncodeABC(Op::Unwatch, 0, 0, 0));
        }
        fn.code.push_back(EncodeABC(Op::Return, 0, 0, 0));
        fn.positions.assign(fn.code.size(), pos);
    };
    {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, strings);
        nestWatches(*copy.module, loom::kMaxWatchNesting);
        loom::DeserializeResult result = loom::DeserializeModule(loom::SerializeModule(*copy.module, strings), strings);
        if (!result.Ok()) {
            misses.push_back("상한만큼 겹친 watch: 거부했다(" + result.error + ")");
        }
    }
    expectRejected("상한을 넘게 겹친 watch", "watch 가 너무 깊게 겹쳤다",
                   [&](loom::Module& c) { nestWatches(c, loom::kMaxWatchNesting + 1); });
    expectRejected("갈림길 watch·defer 불일치", "갈림길에서 watch·defer 수가 맞지 않는다", [&](loom::Module& c) {
        loom::Proto& fn = *c.functions[twice];
        loom::SourcePos pos = fn.positions[0];
        fn.code = {
            EncodeABC(Op::LoadBool, 0, 0, 0),
            EncodeAsBx(Op::JmpF, 0, 1),
            EncodeABx(Op::Defer, 0, mainDefer),
            EncodeABC(Op::Return, 0, 0, 0),
        };
        fn.positions.assign(fn.code.size(), pos);
    });

    if (!misses.empty()) {
        for (const std::string& miss : misses) {
            reason += (reason.empty() ? "" : "; ") + miss;
        }
        return false;
    }
    return true;
}

bool TestHostTypeTraits(std::string& reason) {
    loom::Host host;
    host.Bind("AddCustomVec", [](CustomVec3 a, CustomVec3 b) -> CustomVec3 {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    });
    host.Property("Origin", []() -> CustomVec3 { return {1.0f, 2.0f, 3.0f}; });
    host.ObjectProperty("Label", [](loom::ObjectHandle) -> CustomText { return {"unit"}; });
    host.ObjectBind("Greet", [](loom::ObjectHandle, CustomText prefix) -> CustomText {
        return {prefix.value + ":ok"};
    });

    const char* source = R"(
script S {
    initial state Idle {
        enter {
            vec3 v = AddCustomVec(Origin, vec3(4, 5, 6));
            string a = self.Label;
            string b = self.Greet(a);
            if (v.x != 5.0 || v.y != 7.0 || v.z != 9.0 || b != "unit:ok") {
                return;
            }
        }
    }
}
)";
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host);
    if (!compiled.module) {
        reason = "HostTypeTraits 테스트 컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    sched.SpawnScript("S");
    sched.Tick();
    if (!sched.TakeErrors().empty()) {
        reason = "HostTypeTraits 테스트 런타임 오류";
        return false;
    }
    return true;
}

bool TestEnumFloatConversion(std::string& reason) {
    loom::Host host;
    double gotArg = 0.0;
    double gotVecX = 0.0;
    host.Bind("TakeFloat", [&](double v) { gotArg = v; });
    host.Bind("TakeVec", [&](loom::Vec2 v) { gotVecX = v.x; });

    const char* source = R"(
enum Kind { A = 2, B = 5 }
script S {
    Kind _k = Kind.A;
    initial state Run {
        enter {
            float f = Kind.B;
            float g = _k + 1.5;
            vec2 v = vec2(_k, 0.0);
            TakeFloat(f + g);
            TakeVec(v);
        }
    }
}
)";
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host);
    if (!compiled.module) {
        reason = "enum-float 변환 컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    sched.SpawnScript("S");
    sched.Tick();
    if (!sched.TakeErrors().empty()) {
        reason = "enum-float 변환 런타임 오류";
        return false;
    }
    if (gotArg != 8.5 || gotVecX != 2.0) {
        reason = std::format("enum-float 변환 결과 불일치: {}, {}", gotArg, gotVecX);
        return false;
    }
    return true;
}

bool TestEnumInt64MaxAndFormatInf(std::string& reason) {
    if (loom::FormatFloat(std::numeric_limits<double>::infinity()) != "inf" ||
        loom::FormatFloat(-std::numeric_limits<double>::infinity()) != "-inf") {
        reason = "FormatFloat(inf) 출력 오류";
        return false;
    }
    loom::Host host;
    const char* source = R"(
enum Big { Max = 9223372036854775807 }
script S {
    initial state Run { enter { int x = Big.Max; } }
}
)";
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host);
    if (!compiled.module) {
        reason = "INT64_MAX enum 컴파일 실패";
        return false;
    }
    return true;
}

// 기준 SplitMix64. StandardRandom 의 파생 함수가 이 수열 위에서 계약대로 값을 내는지(비트까지 같은지) 본다
uint64_t ReferenceSplitMix(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

bool TestStandardRandomDerived(std::string& reason) {
    const uint64_t seed = 12345;  // 자리 잡기 값
    const int count = 64;
    {
        loom::StandardRandom rng(seed);
        uint64_t ref = seed;
        for (int i = 0; i < count; ++i) {
            if (rng.Next() != ReferenceSplitMix(ref)) {
                reason = "Next 가 SplitMix64 수열과 다르다";
                return false;
            }
        }
    }
    {
        // NextFloat 는 위 24비트를 2^24 로 나눈 값이다
        loom::StandardRandom rng(seed);
        uint64_t ref = seed;
        for (int i = 0; i < count; ++i) {
            const float expected = static_cast<float>(ReferenceSplitMix(ref) >> 40) / static_cast<float>(1ULL << 24);
            const float got = rng.NextFloat();
            if (got != expected || got < 0.0f || got >= 1.0f) {
                reason = "NextFloat 가 위 24비트 / 2^24 와 다르거나 [0, 1) 밖이다";
                return false;
            }
        }
    }
    {
        // NextIndex 는 Next() % bound 이고, bound 가 1 이하면 수를 쓰지 않는다
        loom::StandardRandom rng(seed);
        uint64_t ref = seed;
        if (rng.NextIndex(0) != 0 || rng.NextIndex(1) != 0) {
            reason = "NextIndex(0·1) 이 0 이 아니다";
            return false;
        }
        for (size_t bound = 2; bound < 2 + static_cast<size_t>(count); ++bound) {
            if (rng.NextIndex(bound) != static_cast<size_t>(ReferenceSplitMix(ref) % bound)) {
                reason = "NextIndex 가 Next() % bound 와 다르거나 bound 1 이하에서 수를 썼다";
                return false;
            }
        }
    }
    {
        // Shuffle 은 뒤 칸 i 부터 [0, i] 의 한 칸과 바꾸는 피셔-예이츠다
        std::vector<int> got(10);
        for (size_t i = 0; i < got.size(); ++i) {
            got[i] = static_cast<int>(i);
        }
        std::vector<int> expected = got;
        loom::StandardRandom rng(seed);
        loom::Shuffle(std::span<int>(got), rng);
        uint64_t ref = seed;
        for (size_t i = expected.size() - 1; i > 0; --i) {
            std::swap(expected[i], expected[static_cast<size_t>(ReferenceSplitMix(ref) % (i + 1))]);
        }
        if (got != expected) {
            reason = "Shuffle 이 기준 피셔-예이츠와 다른 순서다";
            return false;
        }
    }
    loom::StandardRandom fresh;
    loom::StandardRandom reset(seed);
    reset.Reset();
    if (fresh.Next() != reset.Next()) {
        reason = "기본 생성 상태와 Reset 상태가 다르다";
        return false;
    }
    return true;
}

}  // namespace

// 언어 내장 이름: TickRate·Seconds 는 CompileOptions::tickRate 를 따르고(접기를 켜도 꺼도 같다), 호스트 이름으로 쓸 수 없다
static bool TestBuiltinNames(std::string& reason) {
    loom::CompileOptions options;
    options.tickRate = 30;
    const char* source = "print(TickRate); print(1s == TickRate); int t = 15; print(Seconds(t)); print(Seconds(15));";
    for (bool fold : {true, false}) {
        options.foldConstants = fold;
        bool hadError = false;
        std::string out = loom::DumpRun(source, &hadError, options);
        if (hadError || out != "int 30\nbool true\nfloat 0.5\nfloat 0.5\n") {
            reason = std::format("틱 레이트 30 에서 내장 이름 결과가 다르다(접기 {}): {}", fold, out);
            return false;
        }
    }

    loom::Host host;
    std::string err;
    if (host.Bind(std::string(loom::kSecondsName), [](int64_t ticks) { return ticks; }, &err) >= 0 || err.empty()) {
        reason = "내장 이름 Seconds 의 호스트 함수가 거부되지 않았다";
        return false;
    }
    err.clear();
    if (host.Enum(std::string(loom::kTickRateName), {{"A", 0}}, &err) || err.empty()) {
        reason = "내장 이름 TickRate 의 호스트 enum 이 거부되지 않았다";
        return false;
    }
    return true;
}

// 맨 바깥·스크립트 const 를 모듈에서 이름으로 읽는다. 스크립트 상수는 상속을 펼쳐 조상 것을 함께 갖고,
// 직렬화를 거쳐도 남으며, 타입·배열 번호가 맞지 않는 상수는 역직렬화 검증이 거부한다
bool TestExportedConstants(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    const char* source = R"(
enum Dir { Left, Right = 5 }
record Step { int power; }
const int HP = 3 + 4;
const float SPEED = 1.5;
const string NAME = "bot";
const int DELAY = 0.5s;
const Dir FACING = Dir.Right;
const vec2 AIM = vec2(1, 2);
const int[] ORDER = { 3, 1, 2 };
const Step ONE = { 1 };
const Step[] STEPS = { { 1 } };

script Base {
    public const int BASE_HP = HP * 2;
    public const float[] WEIGHTS = { 0.5, 1 };
    initial state Idle { enter { } }
}
script Child : Base {
    public const bool BOSS = true;
}
)";
    constexpr int kRate = 30;
    loom::CompileOptions opts;
    opts.tickRate = kRate;
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host, opts);
    if (!compiled.module) {
        reason = "상수 내보내기 테스트 컴파일 실패";
        return false;
    }
    // m 의 상수들이 소스와 맞는지 본다(직렬화 전후에 같은 검사를 돌린다)
    auto check = [&](const loom::Module& m, const loom::StringPool& pool, const char* when) {
        auto fail = [&](const std::string& what) {
            reason = std::format("{}: {}", when, what);
            return false;
        };
        auto scalar = [&](const loom::ConstantInfo* c, loom::ValueType type) {
            return c && c->type == type && c->value.type == type && c->array == -1;
        };
        const loom::ConstantInfo* hp = m.FindConstant("HP");
        const loom::ConstantInfo* speed = m.FindConstant("SPEED");
        const loom::ConstantInfo* name = m.FindConstant("NAME");
        const loom::ConstantInfo* delay = m.FindConstant("DELAY");
        const loom::ConstantInfo* facing = m.FindConstant("FACING");
        const loom::ConstantInfo* aim = m.FindConstant("AIM");
        if (!scalar(hp, loom::ValueType::Int) || hp->value.integer != 3 + 4 || !scalar(speed, loom::ValueType::Float) ||
            speed->value.number != 1.5 || !scalar(name, loom::ValueType::String) || pool.Get(name->value.stringId) != "bot" ||
            !scalar(aim, loom::ValueType::Vec2) || aim->value.vec2.x != 1.0f || aim->value.vec2.y != 2.0f) {
            return fail("스칼라 상수 값이 다르다");
        }
        if (!scalar(delay, loom::ValueType::Int) || delay->value.integer != kRate / 2) {
            return fail("초 리터럴 상수가 틱 수가 아니다");
        }
        if (!scalar(facing, loom::ValueType::Int) || facing->value.integer != 5) {
            return fail("enum 상수가 정수 값이 아니다");
        }
        const loom::ConstantInfo* order = m.FindConstant("ORDER");
        const loom::ConstArray* orderArray = order ? m.ArrayOf(*order) : nullptr;
        if (!orderArray || order->type != loom::ValueType::Int || order->value.type != loom::ValueType::Nil ||
            orderArray->elements.size() != 3 || orderArray->elements[0].integer != 3 || orderArray->elements[2].integer != 2) {
            return fail("상수 배열을 읽지 못했다");
        }
        if (m.FindConstant("ONE") || m.FindConstant("STEPS") || m.FindConstant(loom::kTickRateName) ||
            m.FindConstant("BASE_HP") || (hp && m.ArrayOf(*hp))) {
            return fail("레코드 상수·TickRate·스크립트 상수는 맨 바깥 목록에 없어야 한다");
        }
        int base = m.FindScript("Base");
        int child = m.FindScript("Child");
        if (base < 0 || child < 0) {
            return fail("스크립트가 없다");
        }
        const loom::ScriptInfo& b = m.scripts[base];
        const loom::ScriptInfo& c = m.scripts[child];
        const loom::ConstantInfo* baseHp = b.FindConstant("BASE_HP");
        const loom::ConstantInfo* weights = b.FindConstant("WEIGHTS");
        const loom::ConstArray* weightArray = weights ? m.ArrayOf(*weights) : nullptr;
        if (!scalar(baseHp, loom::ValueType::Int) || baseHp->value.integer != (3 + 4) * 2 || !weightArray ||
            weights->type != loom::ValueType::Float || weightArray->elements.size() != 2 ||
            weightArray->elements[1].number != 1.0 || b.FindConstant("BOSS") || b.FindConstant("HP")) {
            return fail("스크립트 상수가 다르다");
        }
        const loom::ConstantInfo* inherited = c.FindConstant("BASE_HP");
        const loom::ConstantInfo* boss = c.FindConstant("BOSS");
        if (!scalar(inherited, loom::ValueType::Int) || inherited->value.integer != baseHp->value.integer ||
            !c.FindConstant("WEIGHTS") || !scalar(boss, loom::ValueType::Bool) || !boss->value.boolean ||
            c.constants.empty() || c.constants.front().name != "BASE_HP") {
            return fail("상속한 스크립트 상수가 다르다(조상 것이 앞이어야 한다)");
        }
        return true;
    };
    if (!check(*compiled.module, strings, "컴파일한 모듈")) {
        return false;
    }

    std::vector<uint8_t> bytes = loom::SerializeModule(*compiled.module, strings);
    loom::StringPool loadedStrings;
    loom::DeserializeResult loaded = loom::DeserializeModule(bytes, loadedStrings);
    if (!loaded.Ok()) {
        reason = "상수가 있는 모듈의 역직렬화 실패: " + loaded.error;
        return false;
    }
    if (!check(*loaded.module, loadedStrings, "역직렬화한 모듈")) {
        return false;
    }

    auto expectRejected = [&](const char* what, auto mutate) {
        loom::DeserializeResult copy = loom::DeserializeModule(bytes, loadedStrings);
        mutate(*copy.module);
        std::vector<uint8_t> broken = loom::SerializeModule(*copy.module, loadedStrings);
        loom::DeserializeResult result = loom::DeserializeModule(broken, loadedStrings);
        if (result.Ok() || result.error.find("상수") == std::string::npos) {
            reason = std::string(what) + " 를 거부하지 않았다: " + result.error;
            return false;
        }
        return true;
    };
    auto constantOf = [](loom::Module& m, std::string_view name) -> loom::ConstantInfo& {
        for (loom::ConstantInfo& c : m.constants) {
            if (c.name == name) {
                return c;
            }
        }
        return m.constants.front();
    };
    return expectRejected("값 타입이 다른 상수", [&](loom::Module& m) { constantOf(m, "HP").type = loom::ValueType::Float; }) &&
           expectRejected("없는 상수 배열 번호", [&](loom::Module& m) { constantOf(m, "ORDER").array = 999; }) &&
           expectRejected("요소 타입이 다른 상수 배열", [&](loom::Module& m) { constantOf(m, "ORDER").type = loom::ValueType::Float; }) &&
           expectRejected("값이 있는 상수 배열", [&](loom::Module& m) { constantOf(m, "ORDER").value = loom::Value::Int(1); }) &&
           expectRejected("스크립트 상수의 잘못된 배열 번호", [&](loom::Module& m) {
               int base = m.FindScript("Base");
               for (loom::ConstantInfo& c : m.scripts[base].constants) {
                   if (c.name == "WEIGHTS") {
                       c.array = -2;
                   }
               }
           });
}

bool TestInvalidTickRate(std::string& reason) {
    loom::Host host;
    loom::StringPool strings;
    for (int badRate : {0, -1}) {
        loom::CompileOptions opts;
        opts.tickRate = badRate;
        loom::CompileResult compiled = loom::CompileSource("script S { initial state R { enter { } } }", strings, host, opts);
        if (compiled.module || compiled.diagnostics.empty()) {
            reason = std::format("tickRate={} 인데 컴파일 오류가 나지 않음", badRate);
            return false;
        }
    }
    return true;
}

bool TestStdlibBitflags(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    const char* src = R"(
int f = SetFlag(0, 1);
f = SetFlag(f, BitShl(1, 2));
if (!HasFlag(f, 5) || HasFlag(f, 7) || !HasAnyFlag(f, 6)) { return false; }
f = ClearFlag(f, 1);
if (f != 4) { return false; }
f = ToggleFlag(f, 4);
if (f != 0) { return false; }
if (BitAnd(6, 3) != 2 || BitOr(4, 1) != 5 || BitXor(5, 3) != 6) { return false; }
if (BitNot(0) != -1) { return false; }
if (BitShl(1, -1) != 0 || BitShl(1, 64) != 0 || BitShr(1, -1) != 0 || BitShr(1, 64) != 0) { return false; }
if (BitShr(-1, 63) != 1) { return false; }
return true;
)";
    loom::CompileResult compiled = loom::CompileSource(src, strings, host);
    if (!compiled.module) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    int id = sched.Spawn(0);
    while (!sched.Idle()) {
        sched.Tick();
    }
    if (!sched.TakeErrors().empty()) {
        reason = "런타임 오류 발생";
        return false;
    }
    const loom::Value& res = sched.At(id).Result();
    if (res.type != loom::ValueType::Bool || !res.boolean) {
        reason = "비트 연산/플래그 검증 실패";
        return false;
    }
    return true;
}

bool TestStdlibMathAndWeighted(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    const char* src = R"(
vec2 r = Rotate2(vec2(1.0, 0.0), DegToRad(90.0));
if (Abs(r.x) > 0.001 || Abs(r.y - 1.0) > 0.001) { return false; }
float da = DeltaAngle(DegToRad(350.0), DegToRad(10.0));
if (Abs(RadToDeg(da) - 20.0) > 0.001) { return false; }
float la = LerpAngle(DegToRad(350.0), DegToRad(10.0), 0.5);
if (Abs(RadToDeg(DeltaAngle(0.0, la))) > 0.001) { return false; }
float ma = MoveTowardsAngle(DegToRad(350.0), DegToRad(10.0), DegToRad(15.0));
if (Abs(RadToDeg(DeltaAngle(DegToRad(5.0), ma))) > 0.001) { return false; }
vec2 m2 = MoveTowards2(vec2(0.0, 0.0), vec2(3.0, 4.0), 2.5);
if (Abs(m2.x - 1.5) > 0.001 || Abs(m2.y - 2.0) > 0.001) { return false; }
vec3 m3 = MoveTowards3(vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 10.0), 3.0);
if (Abs(m3.z - 3.0) > 0.001) { return false; }
if (SignInt(-5) != -1 || SignInt(0) != 0 || SignInt(42) != 1) { return false; }
if (Abs(Repeat(-0.5, 3.0) - 2.5) > 0.001 || Abs(Repeat(3.0, 3.0)) > 0.001) { return false; }
if (Repeat(1.0, 0.0) != 0.0 || Repeat(1.0, -2.0) != 0.0) { return false; }
if (Abs(PingPong(4.0, 3.0) - 2.0) > 0.001 || PingPong(1.0, 0.0) != 0.0 || PingPong(1.0, -1.0) != 0.0) { return false; }
if (MoveTowardsAngle(1.0, 2.0, 0.0) != 1.0 || MoveTowards2(vec2(1.0, 2.0), vec2(5.0, 6.0), 0.0) != vec2(1.0, 2.0)) { return false; }
if (MoveTowards3(vec3(1.0, 2.0, 3.0), vec3(5.0, 6.0, 7.0), -1.0) != vec3(1.0, 2.0, 3.0)) { return false; }
if (RandomWeighted() != -1 || RandomWeighted(0.0, -5.0, 0.0) != -1) { return false; }
if (RandomWeighted(0.0, 10.0, 0.0) != 1 || RandomWeighted(-10.0, 5.0, 0.0) != 1) { return false; }
RandomSeed(123);
int c0 = 0;
int c1 = 0;
for (int i = 0; i < 1000; i++) {
    int idx = RandomWeighted(70.0, 30.0);
    if (idx == 0) { c0++; }
    else if (idx == 1) { c1++; }
    else { return false; }
}
return c0 > 600 && c0 < 800;
)";
    loom::CompileResult compiled = loom::CompileSource(src, strings, host);
    if (!compiled.module) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    int id = sched.Spawn(0);
    while (!sched.Idle()) {
        sched.Tick();
    }
    if (!sched.TakeErrors().empty()) {
        reason = "런타임 오류 발생";
        return false;
    }
    const loom::Value& res = sched.At(id).Result();
    if (res.type != loom::ValueType::Bool || !res.boolean) {
        reason = "수학/가중치 랜덤 검증 실패";
        return false;
    }
    return true;
}

// 선언 순서·레이어 회귀 테스트가 함께 쓰는 도우미. Runner 스크립트의 enter 가 Emit 한 값을 돌려준다.
// 컴파일에 실패하면 nullopt 이고 diag 에 첫 진단을 넣는다
static std::optional<int64_t> CompileAndEmit(const std::vector<loom::SourceUnit>& units, std::string& diag) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    int64_t out = 0;
    host.Bind("Emit(v)", [&](int64_t v) { out = v; });
    loom::StringPool strings;
    loom::CompileResult res = loom::CompileUnits(units, strings, host);
    if (!res.module) {
        diag = res.diagnostics.empty() ? std::string("(진단 없음)") : loom::FormatDiagnostic(res.diagnostics[0]);
        return std::nullopt;
    }
    auto sched = loom::Scheduler::Create(*res.module, host, strings);
    sched->SpawnScript("Runner");
    sched->Tick();
    return out;
}

// 모드가 기본 파일을 같은 경로로 통째로 바꿔(상위 레이어) 이름 순서보다 뒤에 모여도, 다른 기본 파일이 그 파일의 상수·enum 을 쓸 수 있다
static bool TestReplacedFileDeclOrder(std::string& reason) {
    const std::string common = R"(
const int MAX_HP = 100;
enum Team { Red, Blue }
)";
    const std::string grunt = R"(
const int HALF = MAX_HP / 2;
record Unit { Team team; int hp; }
const Unit GRUNT = { team = Team.Blue, hp = HALF };
script Runner {
    initial state Go { enter { Emit(GRUNT.hp + (GRUNT.team == Team.Blue ? 1000 : 0)); } }
}
)";
    std::string diag;
    const std::optional<int64_t> got =
        CompileAndEmit({{"Common.loom", common, 1}, {"Grunt.loom", grunt, 0}}, diag);
    if (!got) {
        reason = "모드가 바꾼 기본 파일의 선언을 다른 기본 파일에서 찾지 못했다: " + diag;
        return false;
    }
    if (*got != 100 / 2 + 1000) {
        reason = std::format("바꾼 파일의 상수·enum 으로 만든 값이 다르다: {}", *got);
        return false;
    }
    return true;
}

// 전역 상수는 선언 순서와 상관없이 참조하고, 뒤에 모이는 모드 파일의 상수가 끌어온 상수의 의존도 먼저 평가하며, 순환은 한 번만 알린다.
// 요소에 오류가 있는 상수 배열도 길이만큼 요소를 가진다
static bool TestConstOrderIndependence(std::string& reason) {
    std::string diag;
    const std::string forward = R"(
const int A = B + 1;
const int B = 2;
const int[] ARR = { N, N + 1 };
const int N = 5;
script Runner {
    initial state Go { enter { Emit(A * 100 + ARR[1]); } }
}
)";
    if (const auto got = CompileAndEmit({{"F.loom", forward, 0}}, diag); !got || *got != 3 * 100 + 6) {
        reason = got ? std::format("뒤에 선언한 상수를 참조한 값이 다르다: {}", *got) : "뒤에 선언한 상수를 참조하지 못했다: " + diag;
        return false;
    }

    const std::string base = R"(
const int A = M;
const int C = 3;
const int D = C + 1;
script Runner {
    initial state Go { enter { Emit(A); } }
}
)";
    const std::string mod = "const int M = D;\n";
    if (const auto got = CompileAndEmit({{"Base.loom", base, 0}, {"Mod.loom", mod, 1}}, diag); !got || *got != 3 + 1) {
        reason = got ? std::format("모드 파일의 상수가 끌어온 상수의 값이 다르다: {}", *got)
                     : "모드 파일의 상수가 끌어온 상수의 의존을 먼저 평가하지 않았다: " + diag;
        return false;
    }

    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    const loom::CompileResult cyc = loom::CompileSource("const int A = B;\nconst int B = A;\n", strings, host);
    if (cyc.module || cyc.diagnostics.size() != 1 || cyc.diagnostics[0].message.find("순환") == std::string::npos) {
        reason = "상수 순환은 순환 진단 하나로 알려야 한다: " +
                 (cyc.diagnostics.empty() ? std::string("(진단 없음)") : cyc.diagnostics[0].message);
        return false;
    }

    // 요소에 오류가 있는 상수 배열을 첨자로 읽어도 컴파일러가 범위 밖을 읽지 않고 진단만 낸다
    loom::StringPool strings2;
    const loom::CompileResult bad = loom::CompileSource(
        "const int[] ARR = { NOPE, 2 };\nconst int Y = ARR[1];\nvoid F() { int x = ARR[0]; }\n", strings2, host);
    if (bad.module || bad.diagnostics.empty() || bad.diagnostics[0].message.find("NOPE") == std::string::npos) {
        reason = "오류 난 상수 배열 요소를 첨자로 읽을 때 진단이 다르다: " +
                 (bad.diagnostics.empty() ? std::string("(진단 없음)") : bad.diagnostics[0].message);
        return false;
    }
    return true;
}

// 효과 추론이 컴파일러와 같은 스코프를 본다. case 섹션·if 몸통에서 선언한 지역은 다른 섹션·바깥의 네임스페이스 호출을 가리지 않는다
static bool TestEffectScopeMatchesCompiler(std::string& reason) {
    const std::string ns = "namespace ModA;\nvoid Slow() { wait 1; }\n";
    const std::string viaSwitch = R"(
void F(int k) {
    switch (k) {
        case 1:
            int ModA = 1;
            break;
        case 2:
            ModA.Slow();
            break;
    }
}
script Runner {
    initial state Go { update { F(2); } }
}
)";
    const std::string viaIf = R"(
void F(bool c) {
    if (c) int ModA = 1;
    ModA.Slow();
}
script Runner {
    initial state Go { update { F(true); } }
}
)";
    for (const std::string* src : {&viaSwitch, &viaIf}) {
        loom::Host host;
        loom::AddStandardLibrary(host);
        loom::StringPool strings;
        const loom::CompileResult res =
            loom::CompileUnits(std::vector<loom::SourceUnit>{{"A.loom", ns, 0}, {"B.loom", *src, 0}}, strings, host);
        if (res.module || res.diagnostics.empty() || res.diagnostics[0].message.find("멈출 수 있는") == std::string::npos) {
            reason += std::string(reason.empty() ? "" : " / ") + (src == &viaSwitch ? "다른 case" : "if 몸통") +
                      "의 지역 변수가 네임스페이스 호출의 효과를 가렸다: " +
                      (res.diagnostics.empty() ? std::string("(진단 없음)") : res.diagnostics[0].message);
        }
    }
    return reason.empty();
}

// 호스트 enum 이름은 private·네임스페이스 안의 enum·record·상수로도 쓸 수 없다(함수와 같은 규칙)
static bool TestHostEnumReservedInNamespace(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    std::string err;
    if (!host.Enum("Mode", {{"Idle", 0}, {"Alert", 1}}, &err)) {
        reason = "호스트 enum 등록 실패: " + err;
        return false;
    }
    const std::vector<std::string> rejected = {
        "private enum Mode { X }\n",
        "namespace ModA;\nenum Mode { X }\n",
        "private record Mode { int a; }\n",
        "namespace ModA;\nconst int Mode = 1;\n",
        "private const int Mode = 1;\n",
    };
    for (const std::string& src : rejected) {
        // 파일 이름이 있어야 private 선언이 파일 번호를 가져 호스트 enum(파일 없음)과 다른 파일로 갈린다
        loom::StringPool strings;
        if (loom::CompileUnits(std::vector<loom::SourceUnit>{{"A.loom", src, 0}}, strings, host).module) {
            reason = "호스트 enum 이름과 같은 선언이 통과했다: " + src;
            return false;
        }
    }
    loom::StringPool strings;
    if (!loom::CompileSource("namespace ModA;\nenum Other { X }\n", strings, host).module) {
        reason = "호스트 enum 과 다른 이름의 네임스페이스 enum 은 통과해야 한다";
        return false;
    }
    return true;
}

// private 선언의 내부 이름(__private#파일#이름)이 컴파일 진단·효과 경로·런타임 호출 스택에 보이지 않는다
// private 상수는 기본으로 모듈 상수 표에 없고, exportPrivateConstants 면 내부 이름으로 남는다(상수 배열 포함)
static bool TestExportPrivateConstants(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    const std::string source = "const int BASE = 2;\nprivate const int HIDDEN = BASE + 3;\nprivate const int[] ROWS = { BASE, HIDDEN };\n"
                               "int Use() { return HIDDEN + ROWS[1]; }\n";
    const std::vector<loom::SourceUnit> units = {{"A.loom", source, 0}};
    const std::string hidden = std::string(loom::kPrivateSymbolPrefix) + "0#HIDDEN";
    const std::string rows = std::string(loom::kPrivateSymbolPrefix) + "0#ROWS";
    loom::StringPool strings;
    loom::CompileResult plain = loom::CompileUnits(units, strings, host);
    loom::CompileOptions options;
    options.exportPrivateConstants = true;
    loom::CompileResult exported = loom::CompileUnits(units, strings, host, options);
    if (!plain.module || !exported.module) {
        reason = "컴파일 실패";
        return false;
    }
    if (plain.module->FindConstant(hidden) || plain.module->FindConstant(rows) || !plain.module->FindConstant("BASE")) {
        reason = "기본 컴파일은 private 상수를 모듈에 남기지 않는다";
        return false;
    }
    const loom::ConstantInfo* h = exported.module->FindConstant(hidden);
    const loom::ConstantInfo* r = exported.module->FindConstant(rows);
    const loom::ConstArray* array = r ? exported.module->ArrayOf(*r) : nullptr;
    if (!h || h->value.type != loom::ValueType::Int || !array || array->elements.size() != 2 ||
        array->elements[1].integer != h->value.integer) {
        reason = "exportPrivateConstants 면 private 상수·상수 배열이 계산된 값으로 남는다";
        return false;
    }
    return true;
}

static bool TestPrivateDisplayName(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    auto firstMessage = [](const loom::CompileResult& res) {
        return res.diagnostics.empty() ? std::string() : res.diagnostics[0].message;
    };
    {
        loom::StringPool strings;
        const std::string msg =
            firstMessage(loom::CompileSource("private enum Dir { Up }\nvoid F() { Dir d = Dir.Left; }\n", strings, host));
        if (msg.find("Dir 에 없는 멤버다") == std::string::npos || msg.find("__private") != std::string::npos) {
            reason = "private enum 진단에 표시 이름을 써야 한다: " + msg;
            return false;
        }
    }
    {
        loom::StringPool strings;
        const std::string msg = firstMessage(loom::CompileSource(
            "private void Nap() { wait 1; }\nscript Runner { initial state Go { update { Nap(); } } }\n", strings, host));
        if (msg.find("Nap") == std::string::npos || msg.find("__private") != std::string::npos) {
            reason = "private 함수의 효과 경로에 표시 이름을 써야 한다: " + msg;
            return false;
        }
    }
    loom::StringPool strings;
    const loom::CompileResult res = loom::CompileSource(R"(
private int Down(int n) { return Down(n + 1); }
script Runner {
    initial state Go { enter { int x = Down(0); } }
}
)",
                                                        strings, host);
    if (!res.module) {
        reason = "private 재귀 스크립트 컴파일 실패: " + firstMessage(res);
        return false;
    }
    auto sched = loom::Scheduler::Create(*res.module, host, strings);
    sched->SpawnScript("Runner");
    sched->Tick();
    const std::vector<loom::Diagnostic> errors = sched->TakeErrors();
    if (errors.empty()) {
        reason = "끝나지 않는 재귀가 런타임 오류를 내지 않았다";
        return false;
    }
    bool sawDown = false;
    for (const loom::StackFrame& frame : errors[0].stack) {
        if (frame.function.find("__private") != std::string::npos) {
            reason = "호출 스택에 private 내부 이름이 보인다: " + frame.function;
            return false;
        }
        sawDown |= frame.function == "Down";
    }
    if (!sawDown) {
        reason = "호출 스택에 private 함수의 표시 이름(Down)이 없다";
        return false;
    }
    return true;
}

// on 핸들러 정보(EventInfo::paramEnums)가 인자마다 enum 타입의 모듈 안 이름을 남긴다. 호스트 enum 은 등록 이름,
// 네임스페이스 enum 은 "Ns.이름", private enum 은 내부 이름, enum 이 아닌 인자는 빈 문자열이다. 상속한 핸들러는
// 선언한 파일에서 푼 이름이고, 같은 이벤트를 다른 enum 타입으로 받으면 컴파일 오류다. 바이트코드 왕복에도 같다
static bool TestEventParamEnums(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    std::string err;
    if (!host.Enum("Side", {{"Left", 0}, {"Right", 1}}, &err) || !host.Enum("Shot", {{"Soft", 0}, {"Hard", 1}}, &err)) {
        reason = "호스트 enum 등록 실패: " + err;
        return false;
    }
    const std::vector<loom::SourceUnit> units = {
        {"base.loom", R"(
private enum Dir { Up, Down }
enum Kind { A, B }
script Base {
    on Hit(Side side, float power, Dir dir, Kind kind) { }
}
)",
         0},
        {"mod.loom", R"(
namespace ModA;
enum Mood { Calm, Angry }
script Child : Base {
    initial state Idle {
        on Feel(Mood mood, string why) { }
    }
    state Other {
        on Feel(ModA.Mood mood, string why) { }
    }
}
)",
         0},
    };
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileUnits(units, strings, host);
    if (!compiled.module) {
        reason = "컴파일 실패: " + (compiled.diagnostics.empty() ? std::string() : compiled.diagnostics[0].message);
        return false;
    }
    const std::string privateDir = std::string(loom::kPrivateSymbolPrefix) + "0#Dir";
    using loom::ValueType;
    // 스크립트·이벤트·기대 인자 타입·기대 enum 이름
    struct Expect {
        const char* script;
        const char* event;
        std::vector<ValueType> params;
        std::vector<std::string> enums;
    };
    const std::vector<Expect> expects = {
        {"Base", "Hit", {ValueType::Int, ValueType::Float, ValueType::Int, ValueType::Int}, {"Side", "", privateDir, "Kind"}},
        {"ModA.Child", "Hit", {ValueType::Int, ValueType::Float, ValueType::Int, ValueType::Int}, {"Side", "", privateDir, "Kind"}},
        {"ModA.Child", "Feel", {ValueType::Int, ValueType::String}, {"ModA.Mood", ""}},
    };
    auto check = [&](const loom::Module& m, const char* where) {
        for (const Expect& e : expects) {
            const loom::ScriptInfo* script = nullptr;
            for (const loom::ScriptInfo& s : m.scripts) {
                script = s.name == e.script ? &s : script;
            }
            const loom::EventInfo* event = script ? script->FindEvent(e.event) : nullptr;
            if (!event || event->params != e.params || event->paramEnums != e.enums) {
                std::string got;
                for (const std::string& name : event ? event->paramEnums : std::vector<std::string>{}) {
                    got += "[" + name + "]";
                }
                reason = std::format("{}: {}.{} 의 인자 enum 이름이 다르다({})", where, e.script, e.event, got);
                return false;
            }
        }
        return true;
    };
    if (!check(*compiled.module, "컴파일")) {
        return false;
    }
    if (loom::DisplaySymbolName(privateDir) != "Dir") {
        reason = "private enum 의 표시 이름은 Dir 이다";
        return false;
    }
    loom::StringPool loadedStrings;
    loom::DeserializeResult loaded = loom::DeserializeModule(loom::SerializeModule(*compiled.module, strings), loadedStrings);
    if (!loaded.Ok() || !check(*loaded.module, "바이트코드 왕복")) {
        if (!loaded.Ok()) {
            reason = "바이트코드 읽기 실패: " + loaded.error;
        }
        return false;
    }

    // 같은 이벤트를 다른 상태·상속에서 다른 enum 타입(또는 int)으로 받으면 거부한다
    const std::vector<std::string> rejected = {
        "script S { initial state A { on Hit(Side s) { } } state B { on Hit(int s) { } } }\n",
        "script S { initial state A { on Hit(Side s) { } } state B { on Hit(Shot s) { } } }\n",
        "script S { on Hit(Side s) { } initial state A { on Hit(Shot s) { } } }\n",
        "script P { initial state A { on Hit(Side s) { } } }\nscript S : P { on Hit(int s) { } }\n",
    };
    for (const std::string& src : rejected) {
        loom::StringPool fresh;
        loom::CompileResult res = loom::CompileSource(src, fresh, host);
        const bool named = !res.diagnostics.empty() && res.diagnostics[0].message.find("이벤트 Hit 의 인자") != std::string::npos;
        if (res.module || !named) {
            reason = "이벤트 인자의 enum 타입이 다른 핸들러를 거부하지 않았다: " + src;
            return false;
        }
    }
    return true;
}

void RunCoreApiTests(int& passed, int& failed) {
    RunTest("Api/host_and_scheduler", TestHostAndSchedulerApi, passed, failed);
    RunTest("Api/multi_file", TestMultiFileCompilation, passed, failed);
    RunTest("Api/string_gc", TestStringGc, passed, failed);
    RunTest("Api/object_member_host", TestObjectMemberHostApi, passed, failed);
    RunTest("Api/value_type_host", TestValueTypeHostApi, passed, failed);
    RunTest("Api/bytecode_serialization", TestBytecodeSerialization, passed, failed);
    RunTest("Api/bytecode_validation", TestBytecodeValidation, passed, failed);
    RunTest("Api/host_type_traits", TestHostTypeTraits, passed, failed);
    RunTest("Api/host_enum", TestHostEnum, passed, failed);
    RunTest("Api/host_enum_types", TestHostEnumTypes, passed, failed);
    RunTest("Api/enum_float_conversion", TestEnumFloatConversion, passed, failed);
    RunTest("Api/enum_int64_max_and_format_inf", TestEnumInt64MaxAndFormatInf, passed, failed);
    RunTest("Api/standard_random_derived", TestStandardRandomDerived, passed, failed);
    RunTest("Api/builtin_names", TestBuiltinNames, passed, failed);
    RunTest("Api/invalid_tick_rate", TestInvalidTickRate, passed, failed);
    RunTest("Api/exported_constants", TestExportedConstants, passed, failed);
    RunTest("Api/stdlib_bitflags", TestStdlibBitflags, passed, failed);
    RunTest("Api/stdlib_math_and_weighted", TestStdlibMathAndWeighted, passed, failed);
    RunTest("Api/replaced_file_decl_order", TestReplacedFileDeclOrder, passed, failed);
    RunTest("Api/const_order_independence", TestConstOrderIndependence, passed, failed);
    RunTest("Api/effect_scope_matches_compiler", TestEffectScopeMatchesCompiler, passed, failed);
    RunTest("Api/host_enum_reserved_in_namespace", TestHostEnumReservedInNamespace, passed, failed);
    RunTest("Api/private_display_name", TestPrivateDisplayName, passed, failed);
    RunTest("Api/event_param_enums", TestEventParamEnums, passed, failed);
    RunTest("Api/export_private_constants", TestExportPrivateConstants, passed, failed);
}
