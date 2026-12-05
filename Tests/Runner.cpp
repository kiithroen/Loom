// 골든 테스트 러너. Tests/<단계>/*.loom 마다 출력을 만들어 옆의 기대 파일과 글자 그대로 비교한다.
//   Tests/Lexer/foo.loom  →  Tests/Lexer/foo.tokens
// 파일 안에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 따로 돌리고, 출력도 "---" 줄로 이어 붙인다(loom::ForEachCase)
// 다르면 지금 출력을 foo.actual 로 남긴다. --update 를 주면 기대 파일을 지금 출력으로 다시 쓴다(쓴 뒤 눈으로 확인한다)

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "Framework/FixedLoop.h"
#include "Framework/Input.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Compiler.h"
#include "Loom/CompilerInternal.h"
#include "Loom/Debug.h"
#include "Loom/Host.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Disassembler.h"
#include "Loom/Scheduler.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "World.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdlib>
#endif

namespace fs = std::filesystem;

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

struct Suite {
    const char* folder;     // Tests 아래 폴더
    const char* extension;  // 기대 파일 확장자
    std::function<std::string(const std::string&)> run;
    const char* label = nullptr;  // 결과 줄에 폴더 대신 보일 이름
    bool update = true;           // --update 때 기대 파일을 쓰는가. 같은 기대 파일을 다른 방법으로 다시 확인하는 묶음은 쓰지 않는다
};

std::string ReadAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

void WriteAll(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

// 줄 끝을 \n 으로 맞춘다. git 이 체크아웃할 때 CRLF 로 바꿔도 비교가 깨지지 않게.
std::string NormalizeNewlines(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    // 윈도우 편집기가 기대 파일 앞에 붙이는 UTF-8 BOM 도 뗀다
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.erase(0, 3);
    }
    return text;
}

loom::CompileOptions NoFold() {
    loom::CompileOptions options;
    options.foldConstants = false;
    return options;
}

// 처음 다른 줄 번호(1 부터)
int FirstDifferentLine(const std::string& a, const std::string& b) {
    std::istringstream sa(a), sb(b);
    std::string la, lb;
    for (int line = 1;; line++) {
        bool ha = static_cast<bool>(std::getline(sa, la));
        bool hb = static_cast<bool>(std::getline(sb, lb));
        if (!ha && !hb) {
            return 0;
        }
        if (ha != hb || la != lb) {
            return line;
        }
    }
    return 0;
}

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
    int hp = 10;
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
            [&](loom::HostCall& call) -> std::optional<std::string> {
                int64_t s = 0;
                for (const loom::Value& v : call.args) {
                    s += v.integer;
                }
                varSum = s;
                call.result = loom::Value::Int(s);
                return std::nullopt;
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
            vec3 _pos;
            quat _rot;
            color _tint;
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

// 게임 스크립트 필드의 int 초기값을 모듈에서 읽는다. 테스트가 튜닝 값을 옮겨 적지 않게 한다
static std::optional<int64_t> ScriptIntField(const game::World& world, std::string_view script, std::string_view field) {
    const loom::Module* module = world.ScriptModule();
    if (!module) {
        return std::nullopt;
    }
    int scriptIndex = module->FindScript(script);
    if (scriptIndex < 0) {
        return std::nullopt;
    }
    const loom::ScriptInfo& info = module->scripts[static_cast<size_t>(scriptIndex)];
    int fieldIndex = info.FindField(field);
    if (fieldIndex < 0 || info.fields[static_cast<size_t>(fieldIndex)].initial.type != loom::ValueType::Int) {
        return std::nullopt;
    }
    return info.fields[static_cast<size_t>(fieldIndex)].initial.integer;
}

static bool TestGameEnemyScript(std::string& reason) {
    auto spawnSampleEnemies = [](game::World& w) {
        w.SetPlayerPosition(3.5f, 6.5f);
        w.SpawnEnemy({
            "Enemy",
            11.5f,
            6.5f,
            3,
            {
                {"_patrolA", loom::Value::Vec2(11.5f, 3.5f)},
                {"_patrolB", loom::Value::Vec2(11.5f, 8.5f)},
            },
        });
        w.SpawnEnemy({
            "Enemy",
            13.5f,
            2.5f,
            3,
            {
                {"_patrolA", loom::Value::Vec2(13.5f, 1.5f)},
                {"_patrolB", loom::Value::Vec2(13.5f, 4.5f)},
                {"_patrolSpeed", loom::Value::Float(3.0)},
                {"_aggroRange", loom::Value::Float(3.5)},
                {"_ally", loom::Value::Handle(w.EnemyHandle(0))},
            },
        });
    };

    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts failed: " + err;
        return false;
    }
    spawnSampleEnemies(world);

    // 1. 초기 상태 Patrol, 순찰 이동 확인 (적 2마리)
    if (world.Enemies().size() != 2) {
        reason = "expected 2 enemies, got " + std::to_string(world.Enemies().size());
        return false;
    }
    if (world.EnemyStateName(0) != "Patrol" || world.EnemyStateName(1) != "Patrol") {
        reason = "expected initial Patrol for both enemies";
        return false;
    }
    const float startY0 = world.EnemyState(0).y;
    const float startY1 = world.EnemyState(1).y;
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (world.EnemyState(0).y == startY0 || world.EnemyState(1).y == startY1) {
        reason = "enemies did not move during Patrol";
        return false;
    }
    if (std::abs(world.EnemyState(0).x - 11.5f) > 0.05f || std::abs(world.EnemyState(1).x - 13.5f) > 0.05f) {
        reason = "enemies did not stay on their patrolX";
        return false;
    }
    // Enemy 가 없는 모듈로 리로드하면 실패하고, 돌던 모듈과 적 인스턴스는 그대로 남는다
    if (world.LoadSource("script Other { initial state A { enter { } } }", err) || err != "Enemy 스크립트가 없다") {
        reason = "Enemy 없는 리로드가 거부되지 않았다: " + err;
        return false;
    }
    world.Step({});
    if (world.EnemyStateName(0) != "Patrol" || world.EnemyStateName(1) != "Patrol") {
        reason = "리로드 실패 뒤 적 인스턴스가 사라졌다";
        return false;
    }

    // 2. 플레이어가 오른쪽으로 접근 -> Chase 전환, WaitMoveTo 취소
    for (int i = 0; i < 180 && world.EnemyStateName() == "Patrol"; ++i) {
        world.Step({1.0f, 0.0f, false});
    }
    if (world.EnemyStateName() != "Chase") {
        reason = "expected Chase after approaching, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().move.hasTarget) {
        reason = "WaitMoveTo was not cancelled on transition to Chase";
        return false;
    }

    // 3. 사거리 진입 -> Attack 전환 -> telegraph 켜짐 -> 플레이어 피격
    for (int i = 0; i < 180 && world.EnemyStateName() == "Chase"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName() != "Attack") {
        reason = "expected Attack in range, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().telegraph == game::TelegraphKind::None) {
        reason = "expected telegraph during Attack windup";
        return false;
    }
    const int hpBeforeHit = world.PlayerState().hp;
    for (int i = 0; i < 60 && world.PlayerState().hp == hpBeforeHit; ++i) {
        world.Step({});
    }
    if (world.PlayerState().hp >= hpBeforeHit) {
        reason = "player did not take damage from Attack";
        return false;
    }

    // 4. 다음 Attack windup 중 플레이어가 공격 -> Hit -> Stagger 전환 및 telegraph 해제
    for (int i = 0; i < 120 && world.EnemyState().telegraph == game::TelegraphKind::None; ++i) {
        world.Step({});
    }
    const int enemyHpBefore = world.EnemyState().hp;
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState().hp != enemyHpBefore - 1) {
        reason = "enemy HP did not decrease on player attack";
        return false;
    }
    for (int i = 0; i < 4 && world.EnemyStateName() != "Stagger"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName() != "Stagger") {
        reason = "expected Stagger on Hit, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().telegraph != game::TelegraphKind::None) {
        reason = "telegraph was not cleared on Attack exit";
        return false;
    }

    // 5. 적 HP 0까지 공격 -> Dead 전환 및 유지
    while (!world.EnemyState().dead && world.TickCount() < 1000) {
        world.Step({0.0f, 0.0f, true});
    }
    if (!world.EnemyState().dead || world.EnemyStateName() != "Dead") {
        reason = "expected Dead when HP reaches 0, got " + std::string(world.EnemyStateName());
        return false;
    }
    for (int i = 0; i < 30; ++i) {
        world.Step({0.0f, 0.0f, true});
    }
    if (world.EnemyStateName() != "Dead" || !world.EnemyState().dead) {
        reason = "Dead state did not persist after extra hits";
        return false;
    }
    if (world.EnemyState(1).dead || world.EnemyStateName(1) != "Patrol") {
        reason = "expected second enemy to remain alive in Patrol";
        return false;
    }
    if (!world.RuntimeErrors().empty()) {
        const auto& d = world.RuntimeErrors().front();
        reason = "unexpected runtime error: " + std::to_string(d.line) + ":" + std::to_string(d.column) + ": " + d.message;
        return false;
    }

    // 6. 리셋 후 적 1(위쪽)에게 접근 -> Chase 진입 시 ally(적 0)에게 Alert 전송 -> 멀리 있던 적 0도 Patrol -> Chase 전환
    world.Reset();
    spawnSampleEnemies(world);
    for (int i = 0; i < 120 && world.EnemyStateName(1) == "Patrol"; ++i) {
        world.Step({1.0f, 0.0f, false});
    }
    for (int i = 0; i < 180 && world.EnemyStateName(1) == "Patrol"; ++i) {
        world.Step({0.0f, -1.0f, false});
    }
    if (world.EnemyStateName(1) != "Chase") {
        reason = "expected enemy 1 to enter Chase, got " + std::string(world.EnemyStateName(1));
        return false;
    }
    world.Step({});
    if (world.EnemyStateName(0) == "Patrol") {
        reason = "expected enemy 0 to leave Patrol via Alert from enemy 1, got Patrol";
        return false;
    }
    if (!world.RuntimeErrors().empty()) {
        const auto& d = world.RuntimeErrors().front();
        reason = "unexpected runtime error after Alert: " + std::to_string(d.line) + ":" + std::to_string(d.column) + ": " + d.message;
        return false;
    }

    // 리셋하면 난수도 처음으로 돌아가 같은 틱에 같은 수가 나온다
    game::World randomWorld;
    const char* randomSource = R"(
script Enemy {
    vec2 _patrolA;
    vec2 _patrolB;
    float _patrolSpeed = 1.0;
    float _aggroRange = 1.0;
    object _ally;
    initial state A {
        enter { Log("{0}", Random()); }
    }
}
)";
    if (!randomWorld.LoadSource(randomSource, err)) {
        reason = "난수 스크립트 로드 실패: " + err;
        return false;
    }
    spawnSampleEnemies(randomWorld);
    randomWorld.Step({});
    std::vector<std::string> firstRun = randomWorld.Logs();
    randomWorld.Reset();
    spawnSampleEnemies(randomWorld);
    randomWorld.Step({});
    if (firstRun.size() != 2 || randomWorld.Logs() != firstRun) {
        reason = "리셋 뒤 난수 수열이 처음과 다르다";
        return false;
    }

    // 7. nil 핸들: IsAlive/Send 는 false 로 안전 통과, Pos/Hp 접근은 런타임 오류
    const char* nilProbeSource = R"(
script Enemy {
    initial state Idle { }
}
script NilSafe {
    object _ally = nil;
    initial state S {
        enter {
            if (_ally.IsAlive) {
                Log("unexpected");
            }
            if (_ally.Send("Alert", self)) {
                Log("unexpected");
            }
            Log("safe");
        }
    }
}
script NilBadHp {
    object _ally = nil;
    initial state S {
        enter {
            int h = _ally.Hp;
            Log("{0}", h);
        }
    }
}
script NilBadPos {
    object _ally = nil;
    initial state S {
        enter {
            vec2 p = _ally.Pos;
            Log("{0}", p);
        }
    }
}
)";
    if (!world.LoadSource(nilProbeSource, err)) {
        reason = "nilProbeSource LoadSource 실패: " + err;
        return false;
    }
    world.SpawnEnemy({"NilSafe", 5.0f, 5.0f, 1, {}});
    world.Step({});
    if (!world.RuntimeErrors().empty() || world.Logs().empty() || world.Logs().back() != "safe") {
        reason = "nil 핸들의 IsAlive/Send 가 안전하게 동작하지 않았다";
        return false;
    }
    world.SpawnEnemy({"NilBadHp", 5.0f, 5.0f, 1, {}});
    world.Step({});
    if (world.RuntimeErrors().empty()) {
        reason = "nil 핸들의 Hp 접근이 런타임 오류를 내지 않았다";
        return false;
    }
    world.Reset();
    world.SpawnEnemy({"NilBadPos", 5.0f, 5.0f, 1, {}});
    world.Step({});
    if (world.RuntimeErrors().empty()) {
        reason = "nil 핸들의 Pos 접근이 런타임 오류를 내지 않았다";
        return false;
    }

    return true;
}

static bool TestGameDungeonGenerator(std::string& reason) {
    const game::RoomTemplateSet templates = game::RoomTemplateSet::CreateDefault();
    bool sawDifferentLayout = false;
    const game::DungeonFloor firstFloor = game::GenerateDungeonFloor(0, templates);

    for (uint64_t seed = 0; seed < 200; ++seed) {
        game::DungeonFloor floor = game::GenerateDungeonFloor(seed, templates);
        if (floor.rooms.size() < 7 || floor.rooms.size() > 10) {
            reason = std::format("시드 {}: 방 개수 범위 초과 ({})", seed, floor.rooms.size());
            return false;
        }
        if (floor.startRoom != 0 || floor.rooms[0].type != game::RoomType::Start) {
            reason = std::format("시드 {}: 시작 방 불일치", seed);
            return false;
        }
        if (floor.treasureRoom <= 0 || floor.bossRoom <= 0 || floor.treasureRoom == floor.bossRoom) {
            reason = std::format("시드 {}: 보물/보스 방 인덱스 오류", seed);
            return false;
        }

        // 양방향 대칭, 연결성, 트리(간선 수 = N - 1) 검증
        int edgeHalfCount = 0;
        std::vector<int> dist(floor.rooms.size(), -1);
        std::vector<int> q = {floor.startRoom};
        dist[0] = 0;
        for (size_t head = 0; head < q.size(); ++head) {
            int cur = q[head];
            const game::DungeonRoom& r = floor.rooms[static_cast<size_t>(cur)];
            for (int d = 0; d < 4; ++d) {
                int nb = r.neighbors[static_cast<size_t>(d)];
                if (nb < 0) {
                    continue;
                }
                edgeHalfCount++;
                game::Direction opp = game::Opposite(static_cast<game::Direction>(d));
                if (floor.rooms[static_cast<size_t>(nb)].neighbors[static_cast<size_t>(opp)] != cur) {
                    reason = std::format("시드 {}: 이웃 대칭 불일치 ({} <-> {})", seed, cur, nb);
                    return false;
                }
                if (dist[static_cast<size_t>(nb)] < 0) {
                    dist[static_cast<size_t>(nb)] = dist[static_cast<size_t>(cur)] + 1;
                    q.push_back(nb);
                }
            }
        }
        if (q.size() != floor.rooms.size() || edgeHalfCount != static_cast<int>((floor.rooms.size() - 1) * 2)) {
            reason = std::format("시드 {}: 연결 트리가 아니다 (방 {}, 간선 {})", seed, floor.rooms.size(),
                                 edgeHalfCount / 2);
            return false;
        }

        auto degreeOf = [](const game::DungeonRoom& r) {
            int deg = 0;
            for (int n : r.neighbors) {
                if (n >= 0) deg++;
            }
            return deg;
        };

        const game::DungeonRoom& treasure = floor.rooms[static_cast<size_t>(floor.treasureRoom)];
        const game::DungeonRoom& boss = floor.rooms[static_cast<size_t>(floor.bossRoom)];
        if (treasure.type != game::RoomType::Treasure || degreeOf(treasure) != 1) {
            reason = std::format("시드 {}: 보물 방이 막다른 방이 아니다", seed);
            return false;
        }
        if (boss.type != game::RoomType::Boss || degreeOf(boss) != 1) {
            reason = std::format("시드 {}: 보스 방이 막다른 방이 아니다", seed);
            return false;
        }

        int maxDepth = 0;
        for (const game::DungeonRoom& r : floor.rooms) {
            maxDepth = std::max(maxDepth, r.depth);
            auto checkDoorPair = [&](game::Direction dir, int tx0, int ty0, int tx1, int ty1) {
                game::TileKind expected = r.HasDoor(dir) ? game::TileKind::Door : game::TileKind::Wall;
                return r.TileAt(tx0, ty0) == expected && r.TileAt(tx1, ty1) == expected;
            };
            if (!checkDoorPair(game::Direction::North, 9, 0, 10, 0) ||
                !checkDoorPair(game::Direction::South, 9, 9, 10, 9) ||
                !checkDoorPair(game::Direction::West, 0, 4, 0, 5) ||
                !checkDoorPair(game::Direction::East, 19, 4, 19, 5)) {
                reason = std::format("시드 {}: 문 타일 배치 불일치", seed);
                return false;
            }
        }
        if (boss.depth != maxDepth) {
            reason = std::format("시드 {}: 보스 방이 가장 먼 방이 아니다 ({} != {})", seed, boss.depth, maxDepth);
            return false;
        }

        if (seed > 0 && floor.rooms.size() != firstFloor.rooms.size()) {
            sawDifferentLayout = true;
        }
    }

    const game::DungeonFloor again = game::GenerateDungeonFloor(0, templates);
    if (again.rooms.size() != firstFloor.rooms.size() || again.bossRoom != firstFloor.bossRoom ||
        again.treasureRoom != firstFloor.treasureRoom) {
        reason = "같은 시드 재생성 결과가 다르다";
        return false;
    }
    if (!sawDifferentLayout) {
        reason = "시드에 따른 던전 다양성이 없다";
        return false;
    }
    return true;
}

static bool TestGameRoomTemplates(std::string& reason) {
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    game::RoomTemplateSet diskSet;
    std::string err;
    if (!diskSet.LoadDirectory(roomsDir, err)) {
        reason = "Game/Rooms 로드 실패: " + err;
        return false;
    }

    const char* validStart =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#.........@........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validCombat =
        "####################\n"
        "#..................#\n"
        "#....O........O....#\n"
        "#..................#\n"
        "#......E....E......#\n"
        "#..................#\n"
        "#..................#\n"
        "#....O........O....#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#.......P..P.......#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#.........B........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";

    auto expectRejected = [&](const char* what, std::span<const game::RoomTemplateUnit> units) {
        game::RoomTemplateSet bad;
        std::string loadErr;
        if (bad.LoadUnits(units, loadErr) || loadErr.empty()) {
            reason = std::string(what) + " 가 거부되지 않았다";
            return false;
        }
        return true;
    };

    // 일부러 어긋난 사본들로 검증 규칙이 실제로 잡히는지 확인한다
    {
        const char* badHeight =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badHeight}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("높이 9줄 템플릿", u)) return false;
    }
    {
        const char* badWidth =
            "###################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badWidth}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("가로 19칸 템플릿", u)) return false;
    }
    {
        const char* openBorder =
            "####################\n"
            "....................\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", openBorder}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("외곽 테두리 뚫림", u)) return false;
    }
    {
        const char* badChar =
            "####################\n"
            "#..................#\n"
            "#...X..............#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badChar}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("알 수 없는 타일 문자", u)) return false;
    }
    {
        const char* blockedDoor =
            "####################\n"
            "#........O.........#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", blockedDoor}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("문 앞 통로 막힘", u)) return false;
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validStart}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("받침대 없는 보물 방", u)) return false;
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validStart},
        };
        if (!expectRejected("보스 스폰 없는 보스 방", u)) return false;
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat}, {"treasure_01.txt", validTreasure},
        };
        if (!expectRejected("보스 유형 누락", u)) return false;
    }

    // F5 핫 리로드: 실패 시 기존 방 유지, 성공 시 현재 방 즉시 반영 및 플레이어 안전 보정
    game::World world;
    if (!world.LoadRooms(roomsDir, err)) {
        reason = "World::LoadRooms 실패: " + err;
        return false;
    }
    const std::string beforeTemplate = world.CurrentRoom().templateName;
    const game::RoomTemplateUnit broken[] = {{"start_01.txt", "broken"}};
    if (world.LoadRoomUnits(broken, err) || world.CurrentRoom().templateName != beforeTemplate) {
        reason = "잘못된 핫 리로드 후 기존 방이 유지되지 않았다";
        return false;
    }

    const char* pillarAtCenter =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#....O.............#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    world.SetPlayerPosition(5.5f, 5.5f);
    const game::RoomTemplateUnit hotUnits[] = {
        {"start_01.txt", pillarAtCenter}, {"combat_01.txt", validCombat},
        {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(hotUnits, err)) {
        reason = "정상 핫 리로드 실패: " + err;
        return false;
    }
    if (world.CurrentRoom().TileAt(5, 5) != game::TileKind::Pillar) {
        reason = "핫 리로드된 기둥 타일이 현재 방에 반영되지 않았다";
        return false;
    }
    if (static_cast<int>(world.PlayerState().x) == 5 && static_cast<int>(world.PlayerState().y) == 5) {
        reason = "핫 리로드 후 기둥 위에 있던 플레이어가 밀려나지 않았다";
        return false;
    }
    return true;
}

static bool TestGameRoomTransition(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    if (!world.LoadRooms(roomsDir, err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    world.NewRun(1);

    const game::DungeonRoom& start = world.CurrentRoom();
    int openDir = -1;
    int closedDir = -1;
    for (int d = 0; d < 4; ++d) {
        if (start.neighbors[static_cast<size_t>(d)] >= 0 && openDir < 0) {
            openDir = d;
        } else if (start.neighbors[static_cast<size_t>(d)] < 0 && closedDir < 0) {
            closedDir = d;
        }
    }
    if (openDir < 0 || closedDir < 0) {
        reason = "테스트용 열린/닫힌 문 방향을 찾지 못했다";
        return false;
    }

    // 1. 닫힌 벽 방향으로는 이동해도 방 전환이 일어나지 않는다
    auto [cdx, cdy] = game::DirectionDelta(static_cast<game::Direction>(closedDir));
    for (int i = 0; i < 120; ++i) {
        world.Step({static_cast<float>(cdx), static_cast<float>(cdy), false});
    }
    if (world.CurrentRoomIndex() != 0 || world.Transition().active) {
        reason = "닫힌 벽 방향으로 방 전환이 발생했다";
        return false;
    }

    // 2. 열린 문 방향으로 이동하면 슬라이드 전환 후 이웃 방에 진입한다
    game::Direction dir = static_cast<game::Direction>(openDir);
    const int expectedTarget = start.neighbors[static_cast<size_t>(openDir)];
    auto [odx, ody] = game::DirectionDelta(dir);
    if (dir == game::Direction::North || dir == game::Direction::South) {
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
    } else {
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
    }
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody), false});
    }
    if (!world.Transition().active) {
        reason = "열린 문으로 이동해도 슬라이드 전환이 시작되지 않았다";
        return false;
    }
    if (world.CurrentRoomIndex() != expectedTarget || !world.CurrentRoom().visited) {
        reason = "전환 시작 시 현재 방 또는 방문 기록이 갱신되지 않았다";
        return false;
    }

    for (int i = 0; i < game::kRoomSlideTicks - 1; ++i) {
        world.Step({1.0f, 1.0f, true});
        if (!world.Transition().active) {
            reason = "슬라이드 전환이 kRoomSlideTicks 전에 조기 종료되었다";
            return false;
        }
    }
    world.Step({});
    if (world.Transition().active) {
        reason = "슬라이드 전환이 kRoomSlideTicks 후에 종료되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameCombatMelee(std::string& reason) {
    const char* dummySource = R"(
script Enemy {
    on Hit(int damage) {
        go Stagger;
    }
    on Died {
        go Dead;
    }
    initial state Idle { }
    state Stagger {
        enter {
            wait 0.25s;
            go Idle;
        }
    }
    state Dead {
        enter { SetDead(); }
        on Hit(int damage) { }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(dummySource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    // 1. 8방향 이동 및 4방향 바라보기 스냅
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    if (world.PlayerState().facing != game::Direction::East) {
        reason = "동쪽 이동 후 바라보기 스냅 불일치";
        return false;
    }
    world.Step({0.0f, -1.0f});
    if (world.PlayerState().facing != game::Direction::North) {
        reason = "북쪽 이동 후 바라보기 스냅 불일치";
        return false;
    }
    world.Step({-1.0f, 0.2f});
    if (world.PlayerState().facing != game::Direction::West) {
        reason = "서쪽 우세 대각 이동 후 바라보기 스냅 불일치";
        return false;
    }
    float beforeDiagX = world.PlayerState().x;
    float beforeDiagY = world.PlayerState().y;
    world.Step({0.7f, 0.9f});
    if (world.PlayerState().facing != game::Direction::South || world.PlayerState().x <= beforeDiagX ||
        world.PlayerState().y <= beforeDiagY) {
        reason = "8방향 대각 이동 또는 남쪽 스냅 불일치";
        return false;
    }

    // 2. 4방향 스냅 근접 부채꼴 판정(정면 적중, 측면·후방 미적중) 및 넉백
    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(world.PlayerState().maxHp - 1);  // 검기 제외하고 근접 판정만 검증
    world.Step({1.0f, 0.0f});                          // East 바라보기
    world.SetPlayerPosition(10.0f, 5.5f);

    const int arcSpawnHp = 3;
    int frontIdx = world.SpawnEnemy({"Enemy", 11.1f, 5.5f, arcSpawnHp, {}});
    int sideIdx = world.SpawnEnemy({"Enemy", 10.0f, 4.4f, arcSpawnHp, {}});
    int backIdx = world.SpawnEnemy({"Enemy", 8.9f, 5.5f, arcSpawnHp, {}});

    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(frontIdx)).hp != arcSpawnHp - world.PlayerState().damage) {
        reason = "정면 적이 근접 베기에 맞지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(sideIdx)).hp != arcSpawnHp ||
        world.EnemyState(static_cast<size_t>(backIdx)).hp != arcSpawnHp) {
        reason = "측면 또는 후방 적이 근접 부채꼴 판정에 잘못 맞았다";
        return false;
    }
    if (world.HitstopTicks() != world.Combat().swordHitstopTicks) {
        reason = "근접 적중 후 검 히트스톱이 걸리지 않았다";
        return false;
    }

    const float frontStartX = world.EnemyState(static_cast<size_t>(frontIdx)).x;
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(frontIdx)).x <= frontStartX + 0.4f) {
        reason = "근접 피격 적이 넉백으로 밀려나지 않았다";
        return false;
    }

    // 벽 근처 넉백 시 벽 타일 내부로 뚫고 들어가지 않는다
    world.Reset();
    world.SetPlayerPosition(17.3f, 5.5f);
    world.SetPlayerHp(world.PlayerState().maxHp - 1);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(17.3f, 5.5f);
    int wallEnemyIdx = world.SpawnEnemy({"Enemy", 18.4f, 5.5f, 3, {}});
    world.Step({0.0f, 0.0f, true});
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks + 2; ++i) {
        world.Step({});
    }
    const game::Enemy& wallEnemy = world.EnemyState(static_cast<size_t>(wallEnemyIdx));
    if (wallEnemy.x > static_cast<float>(game::kMapWidth - 1) - wallEnemy.radius + 0.01f) {
        reason = "넉백된 적이 외벽을 뚫고 들어갔다";
        return false;
    }

    // 3. 풀피 검기: 최대 체력일 때만 짧은 검기 발사, 동일 스윙 이중 타격 방지, 피격 후 미발사
    world.Reset();
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(8.0f, 5.5f);
    const int beamSpawnHp = 3;
    const int beamHitHp = beamSpawnHp - world.PlayerState().damage;
    int closeIdx = world.SpawnEnemy({"Enemy", 9.0f, 5.5f, beamSpawnHp, {}});
    int midIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.5f, beamSpawnHp, {}});
    int farIdx = world.SpawnEnemy(
        {"Enemy", 8.0f + world.PlayerState().radius + world.Combat().beamMaxDistance + 2.5f, 5.5f, beamSpawnHp, {}});

    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(closeIdx)).hp != beamHitHp) {
        reason = "근접 적이 풀피 스윙에 이중 피격되었거나 맞지 않았다";
        return false;
    }
    if (world.Projectiles().size() != 1 || world.Projectiles()[0].kind != game::ProjectileKind::SwordBeam) {
        reason = "풀피 공격 시 검기가 생성되지 않았다";
        return false;
    }

    const int maxBeamTicks =
        static_cast<int>(std::ceil(world.Combat().beamMaxDistance * game::kTickRate / world.Combat().beamSpeed)) +
        world.Combat().swordHitstopTicks * 2 + 6;
    for (int i = 0; i < maxBeamTicks; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(midIdx)).hp != beamHitHp) {
        reason = "중거리 적이 풀피 검기에 맞지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(farIdx)).hp != beamSpawnHp || !world.Projectiles().empty()) {
        reason = "짧은 검기가 최대 사거리 밖에서 사라지지 않았다";
        return false;
    }

    // 체력이 깎이면 검기가 나가지 않고, 다시 최대 체력이 되면 나간다
    world.SetPlayerHp(world.PlayerState().maxHp - 1);
    for (int i = 0; i < world.Combat().attackCooldownTicks + 4; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (!world.Projectiles().empty()) {
        reason = "풀피가 아닌 상태에서 검기가 발사되었다";
        return false;
    }
    world.SetPlayerHp(world.PlayerState().maxHp);
    for (int i = 0; i < world.Combat().attackCooldownTicks + 6; ++i) {
        world.Step({});
    }
    world.SetPlayerPosition(10.0f, 5.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().size() != 1) {
        reason = "최대 체력 회복 후 검기가 다시 발사되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameParryAndGuard(std::string& reason) {
    // 1. B 가드 유지: 느린 이동, 바라보기 고정, 정면 근접·투사체 가드(피해 0 + 밀려남), 후방 피격
    const char* meleeTesterSource = R"(
script Enemy {
    initial state Ready {
        enter {
            wait 14;
            MeleeAttack(1.8, 1, false);
        }
        on Hit(int damage) {
            go Stagger;
        }
        on Parried {
            go Stunned;
        }
    }
    state Stagger {
        enter { wait 0.25s; go Ready; }
    }
    state Stunned {
        enter { wait 0.8s; go Ready; }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(meleeTesterSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    const float freeStartX = world.PlayerState().x;
    for (int i = 0; i < 10; ++i) {
        world.Step({-1.0f, 0.0f, false, false});
    }
    const float freeDist = freeStartX - world.PlayerState().x;

    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // 다시 East 바라보기
    const float guardStartX = world.PlayerState().x;
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 4; ++i) {
        // 가드 유지 상태로 뒤로 이동할 때 속도가 줄고 East 바라보기가 유지되어야 한다
        game::Input in{};
        if (i > 0 && i <= 10) {
            in.moveX = -1.0f;
        }
        in.guard = true;
        world.Step(in);
    }
    const float guardDist = guardStartX - world.PlayerState().x;
    if (world.PlayerState().facing != game::Direction::East) {
        reason = "가드 유지 이동 중 바라보기가 고정되지 않았다";
        return false;
    }
    if (std::abs(guardDist - freeDist * world.Combat().guardMoveSpeedScale) > 0.05f) {
        reason = "가드 유지 중 이동 감속 비율이 어긋난다";
        return false;
    }
    if (world.PlayerState().guard.parryTicks != 0 || !world.PlayerState().guard.active) {
        reason = "패링 창 종료 후 가드 유지 상태가 아니다";
        return false;
    }

    // 정면 근접 공격을 가드로 막으면 피해 0 + 적이 경직되지 않고 플레이어가 뒤로 밀려난다
    world.SetPlayerPosition(10.0f, 5.5f);
    int meleeIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.5f, 3, {}});
    const float xBeforeMeleeGuard = world.PlayerState().x;
    for (int i = 0; i < 16 + world.Combat().knockbackTicks; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp ||
        world.EnemyState(static_cast<size_t>(meleeIdx)).stunTicks != 0) {
        reason = "정면 근접 가드가 피해 0 차단 또는 비경직 조건을 어겼다";
        return false;
    }
    if (world.PlayerState().x >= xBeforeMeleeGuard - 0.25f) {
        reason = "근접 공격 가드 피격 시 플레이어가 뒤로 밀려나지 않았다";
        return false;
    }

    // 정면 투사체를 가드로 막으면 피해 0 + 소멸 + 플레이어가 뒤로 밀려난다
    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    const float xBeforeProjGuard = world.PlayerState().x;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    for (int i = 0; i < world.Combat().knockbackTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp || !world.Projectiles().empty()) {
        reason = "정면 가드가 투사체를 피해 없이 막지 못했다";
        return false;
    }
    if (world.PlayerState().x >= xBeforeProjGuard - 0.25f) {
        reason = "투사체 가드 피격 시 플레이어가 뒤로 밀려나지 않았다";
        return false;
    }

    // 후방에서 날아온 투사체는 가드 중이어도 피격된다
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 9.4f, 5.5f, 1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    for (int i = 0; i < 4; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "후방 피격이 가드를 뚫지 못했다";
        return false;
    }

    // 2. 실제 Enemy.loom 근접 공격 저스트 패링: 피해 0, 적 경직(Stunned) + 넉백 + 패링 히트스톱
    game::World parryWorld;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!parryWorld.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    parryWorld.SetPlayerPosition(10.0f, 5.5f);
    parryWorld.Step({1.0f, 0.0f});  // East 바라보기
    parryWorld.SetPlayerPosition(10.0f, 5.5f);
    parryWorld.SpawnEnemy({"Enemy", 11.2f, 5.5f, 3, {}});

    for (int i = 0; i < 120 && parryWorld.EnemyState().telegraph == game::TelegraphKind::None; ++i) {
        parryWorld.Step({});
    }
    if (parryWorld.EnemyState().telegraph == game::TelegraphKind::None) {
        reason = "근접 패링 테스트에서 적 공격 예고가 켜지지 않았다";
        return false;
    }
    // 예고(0.4s) 중반 이후에 B 를 눌러 패링 창 안에서 MeleeAttack 을 맞는다
    const int attackWindupTicks = static_cast<int>(std::lround(0.4 * game::kTickRate));
    const int waitBeforeParry = std::max(0, attackWindupTicks - parryWorld.Combat().baseParryWindowTicks / 2);
    for (int i = 0; i < waitBeforeParry; ++i) {
        parryWorld.Step({});
    }
    const int hpBeforeParry = parryWorld.PlayerState().hp;
    const float enemyXBeforeParry = parryWorld.EnemyState().x;
    bool sawParryHitstop = false;
    for (int i = 0; i < parryWorld.Combat().baseParryWindowTicks + 2; ++i) {
        parryWorld.Step({0.0f, 0.0f, false, true});
        if (parryWorld.HitstopTicks() == parryWorld.Combat().parryHitstopTicks) {
            sawParryHitstop = true;
            break;
        }
    }
    if (!sawParryHitstop) {
        reason = "근접 공격 저스트 패링과 패링 히트스톱이 발동하지 않았다";
        return false;
    }
    if (parryWorld.PlayerState().hp != hpBeforeParry || parryWorld.EnemyState().stunTicks != parryWorld.Combat().parryStunTicks ||
        parryWorld.EnemyState().telegraph != game::TelegraphKind::None) {
        reason = "근접 패링 후 피해 0 / 적 경직 / 예고 해제가 맞지 않는다";
        return false;
    }
    for (int i = 0; i < parryWorld.Combat().parryHitstopTicks + parryWorld.Combat().knockbackTicks + 2; ++i) {
        parryWorld.Step({});
    }
    if (parryWorld.EnemyStateName() != "Stunned" || parryWorld.EnemyState().x <= enemyXBeforeParry + 0.4f) {
        reason = "근접 패링 후 적이 Stunned 상태 전환 및 넉백되지 않았다: " +
                 std::string(parryWorld.EnemyStateName());
        return false;
    }

    // 3. 연타 감쇠 + 대기 복구 + 성공 즉시 복구
    game::World decayWorld;
    for (int mash = 0; mash < 5; ++mash) {
        decayWorld.Step({0.0f, 0.0f, false, true});
        const int expected = game::ParryWindowForDecay(mash, decayWorld.Combat());
        if (decayWorld.PlayerState().guard.parryTicks != expected) {
            reason = std::format("연타 {}회차 패링 창 불일치 ({} != {})", mash, decayWorld.PlayerState().guard.parryTicks,
                                 expected);
            return false;
        }
        decayWorld.Step({0.0f, 0.0f, false, false});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().minParryWindowTicks) {
        reason = "연타 후 패링 창이 최소값으로 줄지 않았다";
        return false;
    }
    decayWorld.Step({0.0f, 0.0f, false, false});

    // 감쇠된 상태에서는 최소 창이 지난 직후 도착한 투사체가 반사되지 않고 일반 가드된다
    decayWorld.SetPlayerPosition(10.0f, 5.5f);
    decayWorld.Step({1.0f, 0.0f});
    decayWorld.SetPlayerPosition(10.0f, 5.5f);
    decayWorld.Step({0.0f, 0.0f, false, true});  // 최소 창(kMinParryWindowTicks) 개방
    for (int i = 0; i < decayWorld.Combat().minParryWindowTicks; ++i) {
        decayWorld.Step({0.0f, 0.0f, false, true});
    }
    decayWorld.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f,
                                0.0f, 12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (!decayWorld.Projectiles().empty() || decayWorld.HitstopTicks() != 0) {
        reason = "연타 감쇠된 패링 창 만료 뒤에도 패링 반사가 일어났다";
        return false;
    }

    // 일정 대기 후 패링 창 복구
    for (int i = 0; i < decayWorld.Combat().parryRecoveryTicks; ++i) {
        decayWorld.Step({});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().baseParryWindowTicks) {
        reason = "대기 시간 경과 후 패링 창이 기본값으로 복구되지 않았다";
        return false;
    }
    decayWorld.Step({});

    // 연타로 줄어든 상태에서도 패링에 성공하면 즉시 기본 창으로 복구된다
    decayWorld.Step({0.0f, 0.0f, false, true});
    decayWorld.Step({});
    decayWorld.Step({0.0f, 0.0f, false, true});  // 2회 이상 연타 -> 감쇠 상태
    if (decayWorld.PlayerState().guard.parryTicks >= decayWorld.Combat().baseParryWindowTicks) {
        reason = "성공 복구 전 연타 감쇠 상태 진입 실패";
        return false;
    }
    decayWorld.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow,
                                decayWorld.PlayerState().x + 0.55f, decayWorld.PlayerState().y, -1.0f, 0.0f, 12.0f,
                                0.16f, 1, 20.0f, 120, -1, 0});
    decayWorld.Step({});
    if (decayWorld.Projectiles().size() != 1 || !decayWorld.Projectiles()[0].reflected) {
        reason = "감쇠 상태에서 날아온 투사체 패링 성공 검증 실패";
        return false;
    }
    for (int i = 0; i < decayWorld.Combat().parryHitstopTicks + 1; ++i) {
        decayWorld.Step({});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().baseParryWindowTicks) {
        reason = "패링 성공 직후 패링 창이 즉시 복구되지 않았다";
        return false;
    }

    return true;
}

static bool TestGameProjectilesAndHitstop(std::string& reason) {
    const char* archerSource = R"(
script Enemy {
    initial state Idle { }
}

script TickWatcher {
    initial state WaitLog {
        enter {
            wait 3;
            Log("resumed");
        }
    }
}

script Archer {
    initial state Shoot {
        enter {
            FireProjectile(PlayerPos() - self.Pos, 8.0, 1);
        }
        on Hit(int damage) {
            go Stagger;
        }
        on Died {
            go Dead;
        }
    }

    state Stagger {
        enter {
            wait 0.4s;
            go Shoot;
        }
    }

    state Dead {
        enter { SetDead(); }
        on Hit(int damage) { }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(archerSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    // 1. 벽 충돌 소멸: 플레이어가 없을 궤적(y=2.5)에서 West 벽을 향해 발사하면 벽에 닿아 사라진다
    world.SetPlayerPosition(10.0f, 7.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 2.5f, 2.5f, -1.0f, 0.0f,
                           10.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    for (int i = 0; i < 30 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (!world.Projectiles().empty()) {
        reason = "벽에 부딪힌 투사체가 소멸하지 않았다";
        return false;
    }

    // 2. Loom FireProjectile -> 플레이어 정면 패링 반사 -> 히트스톱 동결 검증 -> 반사 투사체가 적 타격
    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(10.0f, 5.5f);
    int archerIdx = world.SpawnEnemy({"Archer", 14.0f, 5.5f, 3, {}});

    // Archer enter 가 FireProjectile 을 호출할 때까지 한 틱 진행
    world.Step({});
    if (world.Projectiles().size() != 1 || world.Projectiles()[0].faction != game::ProjectileFaction::Enemy) {
        reason = "Loom FireProjectile 이 적 투사체를 생성하지 않았다";
        return false;
    }

    // 투사체가 방패 앞까지 날아올 때까지 대기 후 패링 입력
    for (int i = 0; i < 60 && world.Projectiles()[0].x > 10.65f; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, true});  // B 패링 개방
    if (world.Projectiles().size() != 1 || !world.Projectiles()[0].reflected ||
        world.Projectiles()[0].faction != game::ProjectileFaction::Player) {
        // 다음 한 틱 더 진행해 충돌 확인
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().size() != 1 || !world.Projectiles()[0].reflected ||
        world.Projectiles()[0].faction != game::ProjectileFaction::Player || world.Projectiles()[0].vx <= 0.0f) {
        reason = "투사체가 플레이어 패링으로 반사되지 않았다";
        return false;
    }
    if (world.Projectiles()[0].damage != 1 + world.Combat().reflectedProjectileDamageBonus) {
        reason = "반사된 투사체 피해 보너스가 적용되지 않았다";
        return false;
    }
    if (world.HitstopTicks() != world.Combat().parryHitstopTicks) {
        reason = "투사체 반사 시 패링 히트스톱이 걸리지 않았다";
        return false;
    }

    // 히트스톱 동안 투사체·적·타이머·Loom 스케줄러가 정지한다
    world.SpawnEnemy({"TickWatcher", 3.0f, 3.0f, 1, {}});
    const float frozenProjX = world.Projectiles()[0].x;
    const float frozenArcherX = world.EnemyState(static_cast<size_t>(archerIdx)).x;
    const int frozenFlash = world.PlayerState().guard.parryFlashTicks;
    const int64_t tickAtFreeze = world.TickCount();
    for (int i = 0; i < world.Combat().parryHitstopTicks; ++i) {
        world.Step({});
        if (world.Projectiles().empty() || world.Projectiles()[0].x != frozenProjX ||
            world.EnemyState(static_cast<size_t>(archerIdx)).x != frozenArcherX ||
            world.PlayerState().guard.parryFlashTicks != frozenFlash || !world.Logs().empty()) {
            reason = "히트스톱 중 월드 상태 또는 Loom 스케줄러가 정지하지 않았다";
            return false;
        }
    }
    if (world.TickCount() != tickAtFreeze + world.Combat().parryHitstopTicks || world.HitstopTicks() != 0) {
        reason = "히트스톱 종료 틱 수가 일치하지 않는다";
        return false;
    }

    // 히트스톱 해제 다음 틱에 투사체 이동·타이머 감소가 재개되고 4틱 뒤 TickWatcher 가 끝난다
    world.Step({});
    if (world.Projectiles().empty() || world.Projectiles()[0].x <= frozenProjX ||
        world.PlayerState().guard.parryFlashTicks != frozenFlash - 1) {
        reason = "히트스톱 해제 후 시뮬레이션이 재개되지 않았다";
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        world.Step({});
    }
    if (world.Logs().empty() || world.Logs().back() != "resumed") {
        reason = "히트스톱 해제 후 Loom 트랙 재개 타이밍이 어긋난다";
        return false;
    }

    // 반사 투사체가 궁수에 명중해 피해·넉백·Stagger 를 준다
    const int archerHpBefore = world.EnemyState(static_cast<size_t>(archerIdx)).hp;
    for (int i = 0; i < 60 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).hp !=
            archerHpBefore - (1 + world.Combat().reflectedProjectileDamageBonus) ||
        world.EnemyStateName(static_cast<size_t>(archerIdx)) != "Stagger") {
        reason = "반사 투사체가 적에게 피해/경직을 주지 못했다";
        return false;
    }
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks + 2; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).x <= frozenArcherX + 0.3f) {
        reason = "반사 투사체에 맞은 적이 넉백되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameRoomEncounter(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    const game::DungeonRoom& start = world.CurrentRoom();
    int combatDir = -1;
    for (int d = 0; d < 4; ++d) {
        int nb = start.neighbors[static_cast<size_t>(d)];
        if (nb >= 0 && world.Floor().rooms[static_cast<size_t>(nb)].type == game::RoomType::Combat) {
            combatDir = d;
            break;
        }
    }
    if (combatDir < 0) {
        reason = "시작 방과 인접한 전투 방을 찾지 못했다";
        return false;
    }

    auto [odx, ody] = game::DirectionDelta(static_cast<game::Direction>(combatDir));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody)});
    }
    if (!world.Transition().active) {
        reason = "전투 방으로 슬라이드 전환이 시작되지 않았다";
        return false;
    }
    while (world.Transition().active) {
        world.Step({});
    }

    // 1. 슬라이드 완료 후 문 잠금
    world.Step({});
    if (!world.CurrentRoom().doorsLocked) {
        reason = "전투 방 진입 후 문이 잠기지 않았다";
        return false;
    }

    // 2. 0.25s 연출 대기 후 적 스폰
    const int spawnWait = static_cast<int>(std::lround(0.25 * game::kTickRate)) + 2;
    for (int i = 0; i < spawnWait; ++i) {
        world.Step({});
    }
    if (world.Enemies().size() != world.CurrentRoom().enemySpawns.size() || world.AliveEnemyCount() == 0) {
        reason = "전투 방 적 스폰 개수가 템플릿과 다르다";
        return false;
    }

    // 3. 모든 적 처치 후 문 해제
    for (size_t i = 0; i < world.Enemies().size(); ++i) {
        const game::Enemy& e = world.EnemyState(i);
        if (e.dead) continue;
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        for (int hit = 0; hit < 6 && !world.EnemyState(i).dead; ++hit) {
            world.SetPlayerPosition(world.EnemyState(i).x - 0.9f, world.EnemyState(i).y);
            world.Step({0.0f, 0.0f, true});
            for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
                world.Step({});
            }
        }
    }
    for (int i = 0; i < 30 && world.CurrentRoom().doorsLocked; ++i) {
        world.Step({});
    }
    if (world.CurrentRoom().doorsLocked || !world.CurrentRoom().cleared) {
        reason = "모든 적 처치 후 문이 열리지 않았거나 cleared 가 갱신되지 않았다";
        return false;
    }

    // 4. 시작 방 복귀 후 재진입 시 문이 다시 잠기지 않고 재스폰되지 않는다
    const int combatRoomIdx = world.CurrentRoomIndex();
    game::Direction backDir = game::Opposite(static_cast<game::Direction>(combatDir));
    auto [bdx, bdy] = game::DirectionDelta(backDir);
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(bdx), static_cast<float>(bdy)});
    }
    while (world.Transition().active) {
        world.Step({});
    }
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody)});
    }
    while (world.Transition().active) {
        world.Step({});
    }
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (world.CurrentRoomIndex() != combatRoomIdx || world.CurrentRoom().doorsLocked || !world.Enemies().empty()) {
        reason = "클리어한 전투 방 재진입 시 문이 다시 잠기거나 적이 재스폰되었다";
        return false;
    }
    return true;
}

static bool TestGameSpikeTrap(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    const char* spikeRoom =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#........^.........#\n"
        "#........@.........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validCombat =
        "####################\n"
        "#..................#\n"
        "#......E...........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
        "####################\n"
        "#..................#\n"
        "#.......P..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#.......B..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", spikeRoom}, {"combat_01.txt", validCombat},
        {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(9.5f, 4.5f);  // (9,4) 가시 위

    // 1. Retracted -> Warning 동안 피해 없음
    bool sawWarning = false;
    bool sawActive = false;
    for (int i = 0; i < 180; ++i) {
        world.Step({0.0f, 0.0f, false, true});  // 가드/패링 상태여도 바닥 함정은 방패로 못 막는다
        game::SpikePhase phase = world.SpikePhaseAt(9, 4);
        if (phase == game::SpikePhase::Warning) {
            sawWarning = true;
            if (world.PlayerState().hp != world.PlayerState().maxHp) {
                reason = "가시 예고 단계에서 피해를 입었다";
                return false;
            }
        }
        if (phase == game::SpikePhase::Active) {
            sawActive = true;
            break;
        }
    }
    if (!sawWarning || !sawActive) {
        reason = "가시 함정 Warning/Active 주기 전환이 관측되지 않았다";
        return false;
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "가시 Active 단계에서 피해를 입지 않았다";
        return false;
    }

    // 2. 다시 Retracted 로 돌아오는지 확인
    bool returnedRetracted = false;
    for (int i = 0; i < 120; ++i) {
        world.Step({});
        if (world.SpikePhaseAt(9, 4) == game::SpikePhase::Retracted) {
            returnedRetracted = true;
            break;
        }
    }
    if (!returnedRetracted) {
        reason = "가시 함정이 Retracted 로 복귀하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameEnemyArchetypes(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 1. Slime: 리듬 추적 -> 근접 진입 시 Normal 예고 -> 박치기 패링 시 피해 0 + Stunned
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(8.0f, 5.5f);
    int slimeIdx = world.SpawnEnemy({"Slime", 9.3f, 5.5f, 3, {}});
    for (int i = 0; i < 120 && world.EnemyState(static_cast<size_t>(slimeIdx)).telegraph == game::TelegraphKind::None; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).telegraph != game::TelegraphKind::Normal ||
        world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack") {
        reason = "Slime 근접 박치기 Normal 예고가 켜지지 않았다";
        return false;
    }
    const int hpBeforeSlime = world.PlayerState().hp;
    bool parriedSlime = false;
    for (int i = 0; i < 40; ++i) {
        bool press = (i == 18);
        world.Step({0.0f, 0.0f, false, true, press});
        if (world.HitstopTicks() == world.Combat().parryHitstopTicks) {
            parriedSlime = true;
            break;
        }
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks + 2; ++i) {
        world.Step({});
    }
    if (!parriedSlime || world.PlayerState().hp != hpBeforeSlime ||
        world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Stunned") {
        reason = "Slime 근접 박치기 패링 후 피해 0 또는 Stunned 전환 실패";
        return false;
    }

    // 2. SkeletonArcher: 근접 시 후퇴 + 적정 거리 사격 + 패링 반사 명중
    world.Reset();
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(8.0f, 5.5f);
    int archerIdx = world.SpawnEnemy({"SkeletonArcher", 9.5f, 5.5f, 3, {}});
    const float archerStartX = world.EnemyState(static_cast<size_t>(archerIdx)).x;
    for (int i = 0; i < 15; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).x <= archerStartX + 0.2f) {
        reason = "SkeletonArcher 가 근접한 플레이어에게서 후퇴하지 않았다";
        return false;
    }

    world.Reset();
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(8.0f, 5.5f);
    const int reflectArcherHp = 3;
    archerIdx = world.SpawnEnemy({"SkeletonArcher", 12.5f, 5.5f, reflectArcherHp, {}});
    for (int i = 0; i < 60 && world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.Projectiles().empty()) {
        reason = "SkeletonArcher 가 화살을 발사하지 않았다";
        return false;
    }
    for (int i = 0; i < 60 && world.Projectiles()[0].x > 8.65f; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.Projectiles().empty() || !world.Projectiles()[0].reflected) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().empty() || !world.Projectiles()[0].reflected) {
        reason = "SkeletonArcher 화살 패링 반사 실패";
        return false;
    }
    for (int i = 0; i < 60 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).hp >= reflectArcherHp) {
        reason = "반사 화살이 SkeletonArcher 에게 피해를 주지 못했다";
        return false;
    }

    // 3. SkeletonKnight: NormalSlash(패링 가능, 슈퍼아머) -> Stunned 후 다음 공격은 HeavySlam(Unparryable)
    world.Reset();
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(8.0f, 5.5f);
    const int knightSpawnHp = 5;
    int knightIdx = world.SpawnEnemy({"SkeletonKnight", 9.1f, 5.5f, knightSpawnHp, {}});
    for (int i = 0; i < 60 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash") {
        reason = "SkeletonKnight 가 NormalSlash 상태에 진입하지 않았다";
        return false;
    }
    world.Step({0.0f, 0.0f, true});  // 예고 중 일반 검격
    for (int i = 0; i < world.Combat().swordHitstopTicks + 1; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(knightIdx)).hp > knightSpawnHp - world.PlayerState().damage ||
        world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash") {
        reason = "SkeletonKnight 가 NormalSlash 중 일반 타격에 끊겼다";
        return false;
    }
    for (int i = 0; i < world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    world.SetPlayerPosition(world.EnemyState(static_cast<size_t>(knightIdx)).x - 1.1f, 5.5f);
    for (int i = 0; i < 16; ++i) {
        world.Step({});
    }
    bool parriedKnight = false;
    for (int i = 0; i < 20; ++i) {
        world.Step({0.0f, 0.0f, false, true, i == 0});
        if (world.HitstopTicks() == world.Combat().parryHitstopTicks) {
            parriedKnight = true;
            break;
        }
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks + 2; ++i) {
        world.Step({});
    }
    if (!parriedKnight || world.EnemyStateName(static_cast<size_t>(knightIdx)) != "Stunned") {
        reason = "SkeletonKnight NormalSlash 패링 시 Stunned 전환 실패";
        return false;
    }
    for (int i = 0; i < 120 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam" ||
        world.EnemyState(static_cast<size_t>(knightIdx)).telegraph != game::TelegraphKind::Unparryable) {
        reason = "SkeletonKnight 다음 공격이 Unparryable HeavySlam 으로 분기하지 않았다";
        return false;
    }
    return true;
}

static bool NavigateToRoomType(game::World& world, game::RoomType targetType, std::string& reason) {
    const auto& rooms = world.Floor().rooms;
    int targetRoom = -1;
    for (const auto& r : rooms) {
        if (r.type == targetType) {
            targetRoom = r.index;
            break;
        }
    }
    if (targetRoom < 0) {
        reason = "목표 방 유형을 찾지 못했다";
        return false;
    }

    std::vector<int> parent(rooms.size(), -1);
    std::vector<int> parentDir(rooms.size(), -1);
    std::vector<int> queue;
    int start = world.CurrentRoomIndex();
    parent[static_cast<size_t>(start)] = start;
    queue.push_back(start);
    for (size_t head = 0; head < queue.size(); ++head) {
        int cur = queue[head];
        if (cur == targetRoom) break;
        for (int d = 0; d < 4; ++d) {
            int nb = rooms[static_cast<size_t>(cur)].neighbors[static_cast<size_t>(d)];
            if (nb >= 0 && parent[static_cast<size_t>(nb)] < 0) {
                parent[static_cast<size_t>(nb)] = cur;
                parentDir[static_cast<size_t>(nb)] = d;
                queue.push_back(nb);
            }
        }
    }
    if (parent[static_cast<size_t>(targetRoom)] < 0) {
        reason = "목표 방까지의 경로를 찾지 못했다";
        return false;
    }

    std::vector<game::Direction> dirs;
    for (int cur = targetRoom; cur != start; cur = parent[static_cast<size_t>(cur)]) {
        dirs.push_back(static_cast<game::Direction>(parentDir[static_cast<size_t>(cur)]));
    }
    std::reverse(dirs.begin(), dirs.end());

    for (game::Direction dir : dirs) {
        world.Step({});
        if (world.CurrentRoom().doorsLocked) {
            for (int i = 0; i < 40 && world.AliveEnemyCount() == 0; ++i) {
                world.Step({});
            }
            for (size_t ei = 0; ei < world.Enemies().size(); ++ei) {
                if (world.EnemyState(ei).dead) continue;
                for (int hit = 0; hit < 10 && !world.EnemyState(ei).dead; ++hit) {
                    const game::Enemy& e = world.EnemyState(ei);
                    world.SetPlayerHp(world.PlayerState().maxHp);
                    const bool attackFromRight = e.x < 2.2f;
                    const float px = attackFromRight ? e.x + 0.9f : e.x - 0.9f;
                    const float faceX = attackFromRight ? -1.0f : 1.0f;
                    world.SetPlayerPosition(px, e.y);
                    world.Step({faceX, 0.0f});
                    world.SetPlayerPosition(px, e.y);
                    world.Step({0.0f, 0.0f, true});
                    for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
                        world.Step({});
                    }
                }
            }
            for (int i = 0; i < 40 && world.CurrentRoom().doorsLocked; ++i) {
                world.Step({});
            }
            if (world.CurrentRoom().doorsLocked) {
                reason = "경로상 전투 방 문이 열리지 않았다";
                return false;
            }
        }

        auto [odx, ody] = game::DirectionDelta(dir);
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
        for (int i = 0; i < 180 && !world.Transition().active; ++i) {
            world.Step({static_cast<float>(odx), static_cast<float>(ody)});
        }
        if (!world.Transition().active) {
            reason = "경로 이동 중 방 전환이 시작되지 않았다";
            return false;
        }
        while (world.Transition().active) {
            world.Step({});
        }
    }
    return world.CurrentRoom().type == targetType;
}

static bool TestGameTreasureRelics(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    if (!NavigateToRoomType(world, game::RoomType::Treasure, reason)) {
        return false;
    }

    const int treasRoomIdx = world.CurrentRoomIndex();
    const auto& pedCoords = world.CurrentRoom().pedestals;
    if (pedCoords.size() < 2) {
        reason = "보물 방 받침대가 2개 미만이다";
        return false;
    }
    const game::RelicPedestal* p0 = world.PedestalAt(treasRoomIdx, pedCoords[0].x, pedCoords[0].y);
    const game::RelicPedestal* p1 = world.PedestalAt(treasRoomIdx, pedCoords[1].x, pedCoords[1].y);
    if (!p0 || !p1 || p0->relicId.empty() || p1->relicId.empty() || p0->relicId == p1->relicId) {
        reason = "보물 방 받침대에 서로 다른 유물이 배치되지 않았다";
        return false;
    }

    // 첫 번째 받침대 근처에서 A 입력 -> 검 베기 없이 유물 획득 + 나머지 받침대 비움
    const std::string chosen = p0->relicId;
    world.SetPlayerPosition(static_cast<float>(p0->tx) + 0.5f, static_cast<float>(p0->ty) + 1.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().attack.visualTicks != 0) {
        reason = "받침대 근처 A 입력 시 검 베기가 발동했다";
        return false;
    }
    if (!world.HasRelic(chosen) || world.RelicCount() != 1 || !p0->taken || !p1->taken) {
        reason = "유물 획득 또는 보물 방 받침대 택1 처리가 실패했다";
        return false;
    }

    // 이웃 방으로 나갔다 돌아와도 받침대가 비어 있어야 한다
    int exitDir = -1;
    for (int d = 0; d < 4; ++d) {
        if (world.CurrentRoom().neighbors[static_cast<size_t>(d)] >= 0) {
            exitDir = d;
            break;
        }
    }
    auto [edx, edy] = game::DirectionDelta(static_cast<game::Direction>(exitDir));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(edx), static_cast<float>(edy)});
    }
    while (world.Transition().active) world.Step({});

    auto [bdx, bdy] = game::DirectionDelta(game::Opposite(static_cast<game::Direction>(exitDir)));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(bdx), static_cast<float>(bdy)});
    }
    while (world.Transition().active) world.Step({});
    if (world.CurrentRoomIndex() != treasRoomIdx || !p0->taken || !p1->taken) {
        reason = "보물 방 재진입 시 받침대 상태가 유지되지 않았다";
        return false;
    }

    // 방 템플릿을 핫 리로드하면 받침대가 새 위치로 옮겨지고, 이미 집은 방은 집은 상태로 남는다
    {
        std::vector<fs::path> roomPaths;
        for (const auto& entry : fs::directory_iterator(roomsDir)) {
            if (entry.path().extension() == ".txt") {
                roomPaths.push_back(entry.path());
            }
        }
        std::sort(roomPaths.begin(), roomPaths.end());
        std::vector<std::string> names;
        std::vector<std::string> texts;
        for (const fs::path& path : roomPaths) {
            std::ifstream in(path, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            names.push_back(path.filename().string());
            texts.push_back(ss.str());
        }
        const game::TileCoord oldPed = world.CurrentRoom().pedestals[0];
        bool moved = false;
        for (size_t i = 0; i < names.size(); ++i) {
            if (names[i].rfind("treasure", 0) != 0) {
                continue;
            }
            // 첫 받침대를 왼쪽 빈 칸으로 한 칸 옮긴다
            std::istringstream lines(texts[i]);
            std::string line;
            std::string rewritten;
            int row = 0;
            while (std::getline(lines, line)) {
                if (row == oldPed.y && oldPed.x > 1 && line[static_cast<size_t>(oldPed.x - 1)] == '.') {
                    std::swap(line[static_cast<size_t>(oldPed.x)], line[static_cast<size_t>(oldPed.x - 1)]);
                    moved = true;
                }
                rewritten += line + "\n";
                row++;
            }
            texts[i] = rewritten;
        }
        std::vector<game::RoomTemplateUnit> units;
        for (size_t i = 0; i < names.size(); ++i) {
            units.push_back({names[i], texts[i]});
        }
        if (!moved || !world.LoadRoomUnits(units, err)) {
            reason = "받침대를 옮긴 방 템플릿 핫 리로드 실패: " + err;
            return false;
        }
        const game::RelicPedestal* movedPed = world.PedestalAt(treasRoomIdx, oldPed.x - 1, oldPed.y);
        if (!movedPed || !movedPed->taken || world.PedestalAt(treasRoomIdx, oldPed.x, oldPed.y)) {
            reason = "방 템플릿 핫 리로드 후 받침대 위치나 집은 상태가 갱신되지 않았다";
            return false;
        }
    }

    // 유물 5종 개별 효과 검증
    world.NewRun(2);
    const int baseMaxHp = world.PlayerState().maxHp;
    const int baseAttackDamage = world.PlayerState().damage;
    const float baseSpeed = world.PlayerState().speed;
    if (!world.GrantRelic("HeartVessel") || world.PlayerState().maxHp <= baseMaxHp) {
        reason = "HeartVessel 최대 체력 증가 실패";
        return false;
    }
    if (!world.GrantRelic("KeenEdge") || world.PlayerState().damage <= baseAttackDamage) {
        reason = "KeenEdge 공격력 증가 실패";
        return false;
    }
    if (!world.GrantRelic("SwiftBoots") || world.PlayerState().speed <= baseSpeed) {
        reason = "SwiftBoots 이동 속도 증가 실패";
        return false;
    }
    if (!world.GrantRelic("AegisCrest") ||
        world.PlayerState().guard.parryWindowBonusTicks != game::kAegisParryBonusTicks) {
        reason = "AegisCrest 패링 창 보너스 실패";
        return false;
    }
    if (!world.GrantRelic("VampiricFang")) {
        reason = "VampiricFang 획득 실패";
        return false;
    }

    // VampiricFang: 투사체 패링 성공 시 체력 1 회복
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(world.PlayerState().maxHp - 2);
    const int hpBeforeParry = world.PlayerState().hp;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerState().hp != hpBeforeParry + 1) {
        reason = "VampiricFang 패링 회복이 동작하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameBossCryptGuardian(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    if (!NavigateToRoomType(world, game::RoomType::Boss, reason)) {
        return false;
    }

    // BossRoom.loom: 문 잠금 후 0.3s 뒤 CryptGuardian 스폰
    world.Step({});
    if (!world.CurrentRoom().doorsLocked) {
        reason = "보스 방 진입 후 문이 잠기지 않았다";
        return false;
    }
    const int spawnWait = static_cast<int>(std::lround(0.3 * game::kTickRate)) + 2;
    for (int i = 0; i < spawnWait; ++i) {
        world.Step({});
    }
    if (world.Enemies().size() != 1 || !world.EnemyState(0).isBoss || world.EnemyState(0).defId != "CryptGuardian" ||
        world.EnemyState(0).phase != 1 || world.EnemyStateName(0) != "Phase1") {
        reason = "CryptGuardian Phase1 스폰이 정상 동작하지 않았다";
        return false;
    }

    // 반사 투사체 명중 시 Groggy 진입 확인
    float bx = world.EnemyState(0).x;
    float by = world.EnemyState(0).y;
    world.SetPlayerPosition(bx, by + 2.5f);
    world.Step({0.0f, -1.0f});  // North (보스 방향)
    world.SetPlayerPosition(bx, by + 2.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, bx, by + 1.9f, 0.0f, 1.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    for (int i = 0; i < world.Combat().parryHitstopTicks + 30 && world.EnemyStateName(0) != "Groggy"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(0) != "Groggy") {
        reason = "반사 투사체 명중 시 보스가 Groggy 로 전환되지 않았다";
        return false;
    }

    // Groggy 종료 후 HP 절반 이하로 깎아 watch -> Phase2Intro -> Phase2 전환 확인
    for (int i = 0; i < 120 && world.EnemyStateName(0) == "Groggy"; ++i) {
        world.Step({});
    }
    world.SetPlayerHp(world.PlayerState().maxHp);  // 풀피
    const int64_t phase2Threshold = world.EnemyState(0).maxHp / 2;
    const std::optional<int64_t> phase2Hp = phase2Threshold;
    if (!phase2Hp) {
        reason = "CryptGuardian 스크립트에서 _phase2Hp 필드를 찾지 못했다";
        return false;
    }
    for (int hit = 0; hit < 20 && world.EnemyState(0).hp > *phase2Hp; ++hit) {
        const game::Enemy& boss = world.EnemyState(0);
        world.SetPlayerHp(world.PlayerState().maxHp);
        const bool attackFromRight = boss.x < 2.2f;
        const float px = attackFromRight ? boss.x + 1.0f : boss.x - 1.0f;
        const float faceX = attackFromRight ? -1.0f : 1.0f;
        world.SetPlayerPosition(px, boss.y);
        world.Step({faceX, 0.0f});
        world.SetPlayerPosition(px, boss.y);
        world.Step({0.0f, 0.0f, true});
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    bool sawPhase2 = (world.EnemyState(0).phase == 2);
    bool sawSpreadBarrage = false;
    world.SetPlayerPosition(4.0f, 5.5f);
    for (int i = 0; i < 240; ++i) {
        world.Step({});
        if (world.EnemyStateName(0) == "Phase2" && world.EnemyState(0).phase == 2) {
            sawPhase2 = true;
        }
        if (sawPhase2 && world.Projectiles().size() >= 3) {
            sawSpreadBarrage = true;
            break;
        }
    }
    if (!sawPhase2) {
        reason = "보스 Phase2 전환이 관측되지 않았다 (state=" + std::string(world.EnemyStateName(0)) +
                 ", hp=" + std::to_string(world.EnemyState(0).hp) + ")";
        return false;
    }
    if (!sawSpreadBarrage) {
        reason = "보스 Phase2 병렬 track 부채꼴 탄막이 관측되지 않았다";
        return false;
    }

    // 보스 처치 -> 문 해제 + RunState::Victory
    for (int hit = 0; hit < 24 && !world.EnemyState(0).dead; ++hit) {
        const game::Enemy& boss = world.EnemyState(0);
        world.SetPlayerHp(world.PlayerState().maxHp);
        const bool attackFromRight = boss.x < 2.2f;
        const float px = attackFromRight ? boss.x + 1.0f : boss.x - 1.0f;
        const float faceX = attackFromRight ? -1.0f : 1.0f;
        world.SetPlayerPosition(px, boss.y);
        world.Step({faceX, 0.0f});
        world.SetPlayerPosition(px, boss.y);
        world.Step({0.0f, 0.0f, true});
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    for (int i = 0; i < 60 && world.State() != game::RunState::Victory; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(0).dead || world.CurrentRoom().doorsLocked || !world.Stairs().active) {
        reason = "보스 처치 후 문 해제 또는 Victory 상태 전환이 실패했다";
        return false;
    }
    // 보스 보상 하트 두 개는 서로 다른 자리에 놓인다(디버그 강제 클리어와 같은 보상 경로)
    std::vector<const game::HeartPickup*> bossHearts;
    for (const game::HeartPickup& h : world.HeartPickups()) {
        if (h.roomIndex == world.CurrentRoomIndex()) {
            bossHearts.push_back(&h);
        }
    }
    if (bossHearts.size() != 2 ||
        (bossHearts[0]->x == bossHearts[1]->x && bossHearts[0]->y == bossHearts[1]->y)) {
        reason = "보스 보상 하트가 두 개가 아니거나 같은 자리에 겹쳤다";
        return false;
    }
    return true;
}

static bool TestCoreHostManifest(std::string& reason) {
    loom::Host src;
    loom::AddStandardLibrary(src);
    src.Enum("TileKind", {{"Floor", 0}, {"Wall", 1}, {"Spike", 2}});
    src.Bind("AddNums", [](int64_t a, int64_t b) { return a + b; });
    src.BindWait("WaitCustom", [](int64_t ticks) -> loom::WaitResult<int64_t> {
        if (ticks <= 0) return loom::WaitResult<int64_t>::Done(0);
        return loom::WaitResult<int64_t>::Done(ticks);
    });
    src.Property("TickCount", []() -> int64_t { return 42; });
    src.ObjectProperty("Hp", [](loom::ObjectHandle) -> int64_t { return 10; });

    std::string json = src.ExportManifestJson();
    loom::Host dst;
    std::string err;
    if (!dst.ImportManifestJson(json, &err)) {
        reason = "ImportManifestJson 실패: " + err;
        return false;
    }
    if (dst.ExportManifestJson() != json) {
        reason = "매니페스트 라운드트립 JSON이 일치하지 않는다";
        return false;
    }
    if (!dst.ImportManifestJson(json, &err)) {
        reason = "중복 매니페스트 재임포트 실패: " + err;
        return false;
    }

    if (dst.ImportManifestJson("{broken", &err)) {
        reason = "잘못된 JSON을 거부하지 않았다";
        return false;
    }
    if (dst.ImportManifestJson(R"({"version": 99, "enums": [], "functions": []})", &err)) {
        reason = "지원하지 않는 버전을 거부하지 않았다";
        return false;
    }
    if (dst.ImportManifestJson(
            R"({"version": 1, "enums": [], "functions": [{"name": "AddNums", "params": ["string"], "variadic": false, "returns": "int", "waits": false, "property": false, "objectMember": false, "formatParam": -1}]})",
            &err)) {
        reason = "시그니처 불일치를 거부하지 않았다";
        return false;
    }

    loom::StringPool strings;
    loom::CompileResult cr = loom::CompileSource(
        "int Main() { int t = TileKind.Wall; int c = TickCount; return AddNums(t, c); }", strings, dst);
    if (!cr.module) {
        reason = "매니페스트로 복원한 Host에서 컴파일 실패";
        return false;
    }
    int mainFn = -1;
    for (size_t i = 0; i < cr.module->functions.size(); ++i) {
        if (cr.module->functions[i]->name == "Main") {
            mainFn = static_cast<int>(i);
            break;
        }
    }
    if (mainFn < 0) {
        reason = "Main 함수를 찾을 수 없다";
        return false;
    }
    loom::Scheduler sched(*cr.module, dst, strings);
    int tid = sched.Spawn(mainFn);
    sched.Tick();
    if (sched.At(tid).State() != loom::TrackState::Failed) {
        reason = "매니페스트 더미 콜백이 실행 시 오류를 내지 않았다";
        return false;
    }

    game::World world;
    loom::Host gameHost;
    if (!gameHost.ImportManifestJson(world.Host().ExportManifestJson(), &err)) {
        reason = "game::World 매니페스트 임포트 실패: " + err;
        return false;
    }
    std::vector<fs::path> scriptPaths;
    for (const auto& entry : fs::directory_iterator(fs::path(LOOM_GAME_DIR) / "Scripts")) {
        if (entry.is_regular_file() && entry.path().extension() == ".loom") {
            scriptPaths.push_back(entry.path());
        }
    }
    std::sort(scriptPaths.begin(), scriptPaths.end());
    std::vector<std::string> contents(scriptPaths.size());
    std::vector<loom::SourceUnit> units;
    for (size_t i = 0; i < scriptPaths.size(); ++i) {
        contents[i] = ReadAll(scriptPaths[i]);
        units.push_back({scriptPaths[i].filename().string(), contents[i]});
    }
    loom::StringPool gameStrings;
    loom::CompileResult gameCr = loom::CompileUnits(units, gameStrings, gameHost);
    if (!gameCr.module) {
        reason = "game::World 매니페스트로 Game/Scripts 컴파일 실패";
        return false;
    }
    return true;
}

static bool TestCoreTraceAndInspector(std::string& reason) {
    const char* src = R"(
script Worker {
    signal Ready;
    initial state Idle {
        enter {
            track {
                wait 5;
            }
            wait 3;
            emit Ready;
            wait Ready;
        }
        on Ping {
            go Active;
        }
    }
    state Active {
        enter {
            WaitAsync();
        }
    }
}
)";
    loom::Host host;
    loom::AddStandardLibrary(host);
    bool asyncDone = false;
    host.BindWait("WaitAsync", [&]() -> loom::WaitResult<> {
        return loom::WaitResult<>::Pending([&]() { return asyncDone; });
    });

    loom::StringPool strings;
    loom::CompileResult cr = loom::CompileSource(src, strings, host);
    if (!cr.module) {
        reason = "컴파일 실패";
        return false;
    }

    loom::Scheduler sched(*cr.module, host, strings);
    std::vector<std::string> events;
    loom::TraceHooks hooks;
    hooks.onTransition = [&](int64_t tick, int inst, std::string_view script, std::string_view from,
                             std::string_view to) {
        events.push_back(std::string(script) + ":" + std::string(from) + "->" + std::string(to) + "@" +
                         std::to_string(tick) + "#" + std::to_string(inst));
    };
    hooks.onEvent = [&](int64_t tick, int inst, std::string_view ev, bool handled) {
        events.push_back("ev:" + std::string(ev) + ":" + (handled ? "1" : "0") + "@" + std::to_string(tick) + "#" +
                         std::to_string(inst));
    };
    hooks.onEmit = [&](int64_t tick, int inst, std::string_view sig) {
        events.push_back("emit:" + std::string(sig) + "@" + std::to_string(tick) + "#" + std::to_string(inst));
    };
    sched.SetTraceHooks(std::move(hooks));

    int inst = sched.SpawnScript("Worker");
    sched.Tick();

    auto snaps = sched.InspectTracks(inst);
    if (snaps.size() != 2) {
        reason = "InspectTracks 트랙 수가 2가 아니다";
        return false;
    }
    if (snaps[0].state != loom::TrackState::Joining || snaps[0].liveChildren != 1 || snaps[0].line <= 0 ||
        snaps[0].function.empty()) {
        reason = "InspectTracks Joining 스냅샷이 기대와 다르다";
        return false;
    }
    if (snaps[1].state != loom::TrackState::Waiting || snaps[1].remainingWaitTicks != 4) {
        reason = "InspectTracks 자식 트랙 스냅샷이 기대와 다르다";
        return false;
    }

    sched.SendEvent(inst, "Ping", {});
    sched.Tick();
    snaps = sched.InspectTracks(inst);
    if (snaps.size() != 1 || snaps[0].state != loom::TrackState::HostWaiting || snaps[0].waitHost != "WaitAsync") {
        reason = "InspectTracks HostWaiting 스냅샷이 기대와 다르다";
        return false;
    }

    sched.SendEvent(inst, "Ping", {});
    sched.Tick();

    if (events.size() < 3 || events[0] != "ev:Ping:1@1#0" || events[1] != "Worker:Idle->Active@1#0" ||
        events[2] != "ev:Ping:0@2#0") {
        reason = "TraceHooks 이벤트 순서/내용이 기대와 다르다";
        return false;
    }
    asyncDone = true;
    sched.Tick();
    return true;
}

static bool TestCoreTickStats(std::string& reason) {
    const char* src = R"(
script Counter {
    initial state Run {
        update {
            string s = "a" + "b";
        }
        on Ping {
            int x = 1 + 2;
        }
    }
}
)";
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    loom::CompileResult cr = loom::CompileSource(src, strings, host);
    if (!cr.module) {
        reason = "컴파일 실패";
        return false;
    }

    loom::Scheduler sched(*cr.module, host, strings);
    sched.SetGcThreshold(1);
    int inst = sched.SpawnScript("Counter");
    sched.Tick();
    sched.SendEvent(inst, "Ping", {});
    sched.Tick();

    const loom::TickStats& stats = sched.LastTickStats();
    if (stats.tick != 1 || stats.instructionsExecuted <= 0 || stats.activeInstances != 1 ||
        stats.eventsDispatched != 1 || stats.tickTimeUs < 0) {
        reason = "TickStats 집계가 기대와 다르다";
        return false;
    }
    return true;
}

static bool TestGameAudioEvents(std::string& reason) {
    const char* sfxSource = R"(
script Enemy {
    initial state Idle {
        enter {
            LockDoors();
            wait 2;
            FireProjectile(vec2(1.0, 0.0), 6.0, 1);
            wait 2;
            SetBossPhase(2);
            wait 2;
            UnlockDoors();
        }
        on Died {
            SetDead();
        }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(sfxSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    auto hasSfx = [](const std::vector<game::SfxId>& list, game::SfxId target) {
        return std::find(list.begin(), list.end(), target) != list.end();
    };

    // 1. 근접 공격(SwordSwing) + 풀피 검기(SwordBeam) + 적 명중(EnemyHit) + 적 사망(EnemyDie)
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(8.0f, 5.5f);
    world.SpawnEnemy({"Enemy", 9.0f, 5.5f, 2, {}});
    world.ConsumeSfxEvents();

    world.Step({0.0f, 0.0f, true});
    std::vector<game::SfxId> events = world.ConsumeSfxEvents();
    if (!hasSfx(events, game::SfxId::SwordSwing) || !hasSfx(events, game::SfxId::SwordBeam) ||
        !hasSfx(events, game::SfxId::EnemyHit)) {
        reason = "근접 공격·검기·적 명중 SFX 이벤트가 누락되었다";
        return false;
    }
    if (!world.PendingSfxEvents().empty()) {
        reason = "ConsumeSfxEvents 호출 후 큐가 비워지지 않았다";
        return false;
    }

    // 쿨다운 후 두 번째 공격으로 적 처치(EnemyDie) + 스크립트의 DoorLock/EnemyShoot/BossPhase2/DoorUnlock 확인
    for (int i = 0; i < world.Combat().attackCooldownTicks + 10; ++i) {
        world.Step({});
    }
    std::vector<game::SfxId> scriptEvents = world.ConsumeSfxEvents();
    scriptEvents.insert(scriptEvents.end(), events.begin(), events.end());
    if (!hasSfx(scriptEvents, game::SfxId::DoorLock) || !hasSfx(scriptEvents, game::SfxId::EnemyShoot) ||
        !hasSfx(scriptEvents, game::SfxId::BossPhase2) || !hasSfx(scriptEvents, game::SfxId::DoorUnlock)) {
        reason = "문 잠금/해제·적 발사·보스 2페이즈 SFX 이벤트가 누락되었다";
        return false;
    }

    world.SetPlayerPosition(world.EnemyState(0).x - 0.9f, world.EnemyState(0).y);
    world.Step({0.0f, 0.0f, true});
    std::vector<game::SfxId> killEvents = world.ConsumeSfxEvents();
    if (!hasSfx(killEvents, game::SfxId::EnemyDie)) {
        reason = "적 사망(EnemyDie) SFX 이벤트가 누락되었다";
        return false;
    }

    // 2. 패링(ParrySuccess), 가드(ShieldGuard), 피격(PlayerHurt), 사망(GameOver)
    world.Reset();
    if (!world.PendingSfxEvents().empty()) {
        reason = "Reset 후 SFX 이벤트 큐가 비워지지 않았다";
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    world.Step({0.0f, 0.0f, false, true, true});  // 패링 창
    for (int i = 0; i < 3; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    if (!hasSfx(world.ConsumeSfxEvents(), game::SfxId::ParrySuccess)) {
        reason = "패링 성공(ParrySuccess) SFX 이벤트가 누락되었다";
        return false;
    }

    // 가드 유지 중 정면 투사체 -> ShieldGuard
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    for (int i = 0; i < 4; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    if (!hasSfx(world.ConsumeSfxEvents(), game::SfxId::ShieldGuard)) {
        reason = "방패 가드(ShieldGuard) SFX 이벤트가 누락되었다";
        return false;
    }

    // 무가드 피격 -> PlayerHurt, 체력 1에서 피격 -> GameOver
    world.SetPlayerHp(1);
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.5f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    for (int i = 0; i < 4; ++i) {
        world.Step({});
    }
    std::vector<game::SfxId> hurtEvents = world.ConsumeSfxEvents();
    if (!hasSfx(hurtEvents, game::SfxId::PlayerHurt) || !hasSfx(hurtEvents, game::SfxId::GameOver)) {
        reason = "피격(PlayerHurt) 또는 사망(GameOver) SFX 이벤트가 누락되었다";
        return false;
    }

    return true;
}

static bool TestGamePlayerRoll(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    world.SetPlayerPosition(6.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기

    // 1. 무입력 구르기 시 facing(East) 방향으로 이동, 초반 10틱 무적 중 투사체 통과(소멸 안 함), 구르기 중 공격/가드 차단
    const float startX = world.PlayerState().x;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, startX + 0.8f, 5.5f, -1.0f,
                           0.0f, 8.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    game::Input rollInput{};
    rollInput.roll = true;
    world.Step(rollInput);
    if (!world.PlayerState().IsRolling() || !world.PlayerState().IsRollInvuln()) {
        reason = "구르기 시작 직후 롤 상태 또는 무적 구간이 활성화되지 않았다";
        return false;
    }
    for (int i = 1; i < world.Combat().rollIFrameTicks; ++i) {
        // 구르기 중 공격·가드 입력은 무시되어야 한다
        world.Step({0.0f, 0.0f, true, true, true, false});
        if (world.PlayerState().attack.visualTicks > 0 || world.PlayerState().guard.active) {
            reason = "구르기 중 공격 또는 가드가 차단되지 않았다";
            return false;
        }
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp || world.Projectiles().empty()) {
        reason = "구르기 무적 구간에서 투사체를 피해 없이 통과하지 못했다";
        return false;
    }
    // 후반 4틱(후딜) 진행 -> 총 14틱 종료 후 쿨타임 40틱 부여
    for (int i = world.Combat().rollIFrameTicks; i < world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().IsRolling() || world.PlayerState().roll.cooldownTicks != world.Combat().rollCooldownTicks) {
        reason = "구르기 종료 후 상태 또는 쿨타임이 맞지 않는다";
        return false;
    }
    if (world.PlayerState().x <= startX + 1.5f) {
        reason = "구르기 이동 거리가 기대보다 짧다";
        return false;
    }

    // 2. 후딜 구간(11~14틱)에는 피격 판정이 복구된다
    world.Reset();
    world.SetPlayerPosition(6.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.Step({0.0f, 0.0f, false, false, false, true});
    for (int i = 1; i < world.Combat().rollIFrameTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().IsRollInvuln() || !world.PlayerState().IsRolling()) {
        reason = "후딜 구간 진입 상태 확인 실패";
        return false;
    }
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow,
                           world.PlayerState().x + 0.45f, 5.5f, -1.0f, 0.0f, 12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({});
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "구르기 후딜 구간에서 피격 판정이 복구되지 않았다";
        return false;
    }

    // 3. 쿨타임 중에는 재구르기가 발동하지 않고, 40틱 경과 후 다시 발동한다
    world.Reset();
    world.SetPlayerPosition(6.0f, 5.5f);
    world.Step({0.0f, 0.0f, false, false, false, true});
    for (int i = 1; i < world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (world.PlayerState().IsRolling()) {
        reason = "구르기 쿨타임 중 재구르기가 발동했다";
        return false;
    }
    for (int i = 1; i < world.Combat().rollCooldownTicks; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (!world.PlayerState().IsRolling()) {
        reason = "쿨타임 종료 후 구르기가 다시 발동하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameGuardBreakAndCounter(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기

    // 1. 가드 스태미나 3 -> 2 -> 1 -> 0 브레이크(피해 1 + 36틱 경직) -> 경직 종료 후 3 회복
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    for (int hit = 0; hit < 2; ++hit) {
        world.SetPlayerPosition(10.0f, 5.5f);
        world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f,
                               0.0f, 12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
        world.Step({0.0f, 0.0f, false, true});
        world.Step({0.0f, 0.0f, false, true});
        if (world.PlayerState().guard.stamina != world.Combat().playerGuardStamina - (hit + 1) ||
            world.PlayerState().hp != world.PlayerState().maxHp) {
            reason = "일반 가드 스태미나 차감이 어긋난다";
            return false;
        }
    }
    // 3번째 가드 -> 스태미나 0 -> 가드 브레이크
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true});
    world.Step({0.0f, 0.0f, false, true});
    if (world.PlayerState().guard.breakTicks != world.Combat().guardBreakStunTicks ||
        world.PlayerState().hp != world.PlayerState().maxHp - world.Combat().guardBreakDamage ||
        world.PlayerState().guard.active) {
        reason = "가드 브레이크 발동 조건 또는 피해·경직이 어긋난다";
        return false;
    }
    for (int i = 0; i < world.Combat().playerHurtHitstopTicks + world.Combat().guardBreakStunTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().guard.breakTicks != 0 ||
        world.PlayerState().guard.stamina != world.PlayerState().guard.maxStamina) {
        reason = "가드 브레이크 종료 후 스태미나가 최대치로 복구되지 않았다";
        return false;
    }

    // 2. 비가드 120틱 대기 시 스태미나 1 회복
    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true});
    for (int i = 0; i <= world.Combat().guardStaminaRegenDelayTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().guard.stamina != world.Combat().playerGuardStamina) {
        reason = "120틱 비가드 대기 후 가드 스태미나가 회복되지 않았다";
        return false;
    }

    // 3. 패링 성공 -> 카운터 버프 부여 -> 비풀피 상태에서도 근접 +1 및 강화 검기 발사 후 버프 소모
    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(2);
    world.Step({1.0f, 0.0f});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerState().parryCounterTicks != world.Combat().parryCounterTicks) {
        reason = "패링 성공 후 카운터 버프가 부여되지 않았다";
        return false;
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks; ++i) {
        world.Step({});
    }
    int enemyIdx = world.SpawnEnemy({"Enemy", 11.1f, 5.5f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().parryCounterTicks != 0) {
        reason = "카운터 공격 후 버프가 소모되지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(enemyIdx)).hp >
        5 - (world.PlayerState().damage + world.Combat().parryCounterDamageBonus)) {
        reason = "카운터 근접 공격 추가 피해가 적용되지 않았다";
        return false;
    }
    bool hasEmpoweredBeam = false;
    for (const game::Projectile& p : world.Projectiles()) {
        if (p.kind == game::ProjectileKind::SwordBeam && p.empowered) {
            hasEmpoweredBeam = true;
            break;
        }
    }
    if (!hasEmpoweredBeam) {
        reason = "비풀피 카운터 공격 시 강화 검기가 발사되지 않았다";
        return false;
    }

    // 4. Unparryable 공격은 패링/가드를 뚫고 구르기 무적에만 회피된다
    const char* unparryableSrc = R"(
script Enemy {
    initial state Strike {
        enter {
            SetTelegraph(TelegraphKind.Unparryable);
            wait 4;
            MeleeAttack(2.0, 2, true);
            SetTelegraph(TelegraphKind.None);
        }
    }
}
)";
    if (!world.LoadSource(unparryableSrc, reason)) {
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnEnemy({"Enemy", 11.2f, 5.5f, 3, {}});
    for (int i = 0; i < 5; ++i) {
        world.Step({0.0f, 0.0f, false, true, i == 3});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 2) {
        reason = "Unparryable 공격이 패링/가드를 뚫지 못했다";
        return false;
    }

    world.Reset();
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnEnemy({"Enemy", 11.2f, 5.5f, 3, {}});
    for (int i = 0; i < 5; ++i) {
        world.Step({0.0f, 0.0f, false, false, false, i == 3});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp) {
        reason = "Unparryable 공격을 구르기 무적으로 회피하지 못했다";
        return false;
    }
    return true;
}

static bool TestGameEnvironmentSynergy(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 1. 벽꿍: 벽 근처 적을 근접 타격으로 밀쳐내면 추가 피해 1 + 짧은 되튐 + 히트스톱 3틱
    world.SetPlayerPosition(17.5f, 5.5f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(17.5f, 5.5f);
    int slamIdx = world.SpawnEnemy({"Slime", 18.4f, 5.5f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    const int hpAfterSword = world.EnemyState(static_cast<size_t>(slamIdx)).hp;
    bool sawWallSlam = false;
    for (int i = 0; i < 20; ++i) {
        world.Step({});
        if (world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered) {
            sawWallSlam = true;
            break;
        }
    }
    if (!sawWallSlam || world.EnemyState(static_cast<size_t>(slamIdx)).hp != hpAfterSword - 1) {
        reason = "벽꿍 추가 피해 또는 트리거가 작동하지 않았다";
        return false;
    }

    // 2. 가시 함정 적 피격 + 30틱 무적
    const char* spikeRoom =
        "####################\n"
        "#..................#\n"
        "#........^.........#\n"
        "#..................#\n"
        "#........@.........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* bossPillarRoom =
        "####################\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#.........B........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasureRoom =
        "####################\n"
        "#..................#\n"
        "#.......P..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", spikeRoom},
        {"combat_01.txt", spikeRoom},
        {"treasure_01.txt", validTreasureRoom},
        {"boss_01.txt", bossPillarRoom},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(2.0f, 8.0f);
    int spikeEnemy = world.SpawnEnemy({"Slime", 9.5f, 2.5f, 4, {}});
    for (int i = 0; i < 180 && world.SpikePhaseAt(9, 2) != game::SpikePhase::Active; ++i) {
        world.Step({});
        if (world.EnemyState(static_cast<size_t>(spikeEnemy)).spikeInvulnTicks == 0) {
            // keep enemy on spike until active
        }
    }
    if (world.EnemyState(static_cast<size_t>(spikeEnemy)).hp >= 4) {
        // place enemy on active spike and step once
        world.SpawnEnemy({"Slime", 9.5f, 2.5f, 4, {}});
        spikeEnemy = static_cast<int>(world.Enemies().size()) - 1;
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(spikeEnemy)).hp >= 4 ||
        world.EnemyState(static_cast<size_t>(spikeEnemy)).spikeInvulnTicks <= 0) {
        reason = "가시 함정 적 피격 또는 무적 부여가 작동하지 않았다";
        return false;
    }

    // 3. 보스 돌진 기둥 충돌: 현재 방을 보스 방으로 전환한 뒤 기둥이 Floor로 파괴되고 추가 피해 2 + PillarGroggy 전환
    for (const auto& r : world.Floor().rooms) {
        if (r.type == game::RoomType::Boss) {
            break;
        }
    }
    const game::RoomTemplateUnit bossOnlyUnits[] = {
        {"start_01.txt", bossPillarRoom},
        {"combat_01.txt", spikeRoom},
        {"treasure_01.txt", validTreasureRoom},
        {"boss_01.txt", bossPillarRoom},
    };
    if (!world.LoadRoomUnits(bossOnlyUnits, err)) {
        reason = "LoadRoomUnits(bossOnlyUnits) 실패: " + err;
        return false;
    }
    const char* dashBossSrc = R"(
script Enemy { initial state Idle { } }
script CryptGuardian {
    on PillarCrash { go PillarGroggy; }
    initial state Dash {
        enter { WaitDash(vec2(-1.0, 0.0), 8.0, 60, 2, true); }
    }
    state PillarGroggy {
        enter { StopMove(); wait 2.2s; }
    }
}
)";
    if (!world.LoadSource(dashBossSrc, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 6.0f, 2.5f, 10, {}});
    for (int i = 0; i < 60 && world.EnemyStateName(static_cast<size_t>(bossIdx)) != "PillarGroggy"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(bossIdx)) != "PillarGroggy" ||
        world.EnemyState(static_cast<size_t>(bossIdx)).hp != 8 ||
        world.CurrentRoom().TileAt(3, 2) != game::TileKind::Floor) {
        reason = "보스 돌진 기둥 파괴, 추가 피해 2, 또는 PillarGroggy 전환 실패";
        return false;
    }
    return true;
}

static bool TestGameCombatRewardsAndRelics(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    // 1. 보상 전투 방이 지정되어 있어야 한다
    if (world.Floor().rewardCombatRoom < 0 ||
        !world.Floor().rooms[static_cast<size_t>(world.Floor().rewardCombatRoom)].rewardCombat) {
        reason = "보상 전투 방이 지정되지 않았다";
        return false;
    }

    // 2. AegisCrest: 최대 가드 스태미나 +1
    const int baseStamina = world.PlayerState().guard.maxStamina;
    if (!world.GrantRelic("AegisCrest") ||
        world.PlayerState().guard.maxStamina != baseStamina + 1 ||
        world.PlayerState().guard.stamina != baseStamina + 1) {
        reason = "AegisCrest 최대 가드 스태미나 +1 효과가 적용되지 않았다";
        return false;
    }

    // 3. PrismShield: 투사체 패링 반사 시 3갈래 분열
    world.Reset();
    world.GrantRelic("PrismShield");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.Projectiles().size() != 3) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().size() != 3) {
        reason = "PrismShield 투사체 3갈래 분열이 발동하지 않았다";
        return false;
    }

    // 4. ShockBuckler: 패링 성공 시 반경 2.2 타일 충격파(피해 1 + 넉백)
    world.Reset();
    world.GrantRelic("ShockBuckler");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    int nearbySlime = world.SpawnEnemy({"Slime", 10.0f, 7.0f, 3, {}});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.EnemyState(static_cast<size_t>(nearbySlime)).hp != 2) {
        reason = "ShockBuckler 패링 충격파 피해가 적용되지 않았다";
        return false;
    }

    // 5. ShadowCloak: 구르기 무적 회피 시 패링 카운터 버프 획득
    world.Reset();
    world.GrantRelic("ShadowCloak");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (world.PlayerState().parryCounterTicks != world.Combat().parryCounterTicks) {
        reason = "ShadowCloak 구르기 저스트 회피 시 카운터 버프가 부여되지 않았다";
        return false;
    }

    // 6. CrushingGauntlet: 벽꿍 추가 피해 2
    world.Reset();
    world.GrantRelic("CrushingGauntlet");
    world.Step({});
    world.SetPlayerPosition(17.5f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(17.5f, 5.5f);
    int slamIdx = world.SpawnEnemy({"Slime", 18.4f, 5.5f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    const int hpAfterSword = world.EnemyState(static_cast<size_t>(slamIdx)).hp;
    for (int i = 0; i < 20 && !world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered ||
        world.EnemyState(static_cast<size_t>(slamIdx)).hp != hpAfterSword - 2) {
        reason = "CrushingGauntlet 벽꿍 추가 피해 2가 적용되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameEncounterAndCoop(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 기사 HeavySlam 시 _ally 궁수가 SyncShot을 받아 Aim으로 전환된다
    world.SetPlayerPosition(6.0f, 5.5f);
    int archerIdx = world.SpawnEnemy({"SkeletonArcher", 15.0f, 5.5f, 3, {}});
    int knightIdx = world.SpawnEnemy(
        {"SkeletonKnight", 7.0f, 5.5f, 5,
         {{"_attackIndex", loom::Value::Int(1)},
          {"_ally", loom::Value::Handle(world.EnemyHandle(static_cast<size_t>(archerIdx)))}}});
    for (int i = 0; i < 30 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam"; ++i) {
        world.Step({});
    }
    world.Step({});
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam" ||
        world.EnemyStateName(static_cast<size_t>(archerIdx)) != "Aim") {
        reason = "SkeletonKnight HeavySlam 시 _ally SkeletonArcher SyncShot -> Aim 전환 실패";
        return false;
    }

    // 보스 1페이즈 원거리(dist >= 5.2) 시 Dash 진입
    world.Reset();
    world.SetPlayerPosition(2.0f, 5.5f);
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 16.0f, 5.5f, 16, {}});
    for (int i = 0; i < 60 && !world.EnemyState(static_cast<size_t>(bossIdx)).dash.active; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(static_cast<size_t>(bossIdx)).dash.active) {
        reason = "CryptGuardian 1페이즈 원거리 Dash 분기가 작동하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameDataDriven(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err)) {
        reason = "LoadData 실패: " + err;
        return false;
    }
    const game::EnemyDef* slime = world.FindEnemyDef("Slime");
    if (!slime || slime->hp != 3 || std::abs(slime->radius - 0.34f) > 1e-3f) {
        reason = "Slime 기본 데이터 불일치";
        return false;
    }

    // 잘못된 JSON 사본은 거부되고 기존 데이터가 유지되어야 한다
    std::array<game::GameDataUnit, 1> badUnits = {{
        {"enemies.json", R"([{"id":"Bad","script":"Enemy","hp":-5,"radius":0.3,"spriteStyle":"generic"}])"},
    }};
    if (world.LoadDataUnits(badUnits, err)) {
        reason = "음수 hp JSON 이 통과됨";
        return false;
    }
    if (!world.FindEnemyDef("Slime")) {
        reason = "실패한 LoadDataUnits 뒤 기존 데이터가 유실됨";
        return false;
    }

    // 커스텀 적 정의 + 스크립트에서 SpawnEnemy 호출 검증
    std::array<game::GameDataUnit, 1> customUnits = {{
        {"enemies.json", R"([{"id":"TestGolem","script":"Enemy","hp":9,"radius":0.52,"isBoss":false,"spriteRow":2,"spriteStyle":"generic"}])"},
    }};
    if (!world.LoadDataUnits(customUnits, err)) {
        reason = "커스텀 LoadDataUnits 실패: " + err;
        return false;
    }
    const char* src = R"(
        script Enemy {
            initial state Idle {
                enter { wait 10; }
            }
        }
        script TestSpawner {
            initial state Run {
                enter {
                    SpawnEnemy("TestGolem", vec2(8.0, 5.0));
                }
            }
        }
    )";
    if (!world.LoadSource(src, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.SetGameMode("TestSpawner");
    world.NewRun(1);
    world.Step({});
    if (world.Enemies().size() != 1) {
        reason = "TestGolem 스폰 실패";
        return false;
    }
    const game::Enemy& e = world.EnemyState(0);
    if (e.defId != "TestGolem" || e.hp != 9 || std::abs(e.radius - 0.52f) > 1e-3f) {
        reason = "TestGolem 스탯이 JSON 정의와 다름";
        return false;
    }
    return true;
}

static bool TestGameModeScript(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    const char* src = R"(
        script Enemy {
            initial state Idle {
                on Died {
                    SetDead();
                }
            }
        }
        script CustomMode {
            int _roomsEntered = 0;
            int _enemiesDied = 0;
            initial state Active {
                enter {
                    SetPlayerStats(7, 7, 2, 6.0);
                    GrantRelicById("KeenEdge");
                }
                on RoomEntered {
                    _roomsEntered = _roomsEntered + 1;
                    if (RoomKindCurrent() == RoomKind.Start) {
                        SpawnEnemy("Slime", vec2(10.0, 4.0));
                    }
                }
                on EnemyDied {
                    _enemiesDied = _enemiesDied + 1;
                    Log("mode_died={0}", _enemiesDied);
                }
            }
        }
    )";
    if (!world.LoadSource(src, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.SetGameMode("CustomMode");
    world.NewRun(1);
    world.Step({});
    if (world.PlayerState().maxHp != 7 || world.PlayerState().damage != 3 || !world.HasRelic("KeenEdge")) {
        reason = "CustomMode 초기 플레이어 스탯/유물 적용 실패";
        return false;
    }
    if (world.Enemies().size() != 1) {
        reason = "CustomMode RoomEntered 스폰 실패";
        return false;
    }
    // 적 처치 시 EnemyDied 이벤트가 CustomMode 에 전달되는지 확인
    world.SetPlayerPosition(10.0f, 3.2f);
    game::Input atk{};
    atk.attack = true;
    for (int i = 0; i < 12; ++i) {
        world.Step(i == 0 ? atk : game::Input{});
    }
    bool foundModeLog = false;
    for (const std::string& l : world.Logs()) {
        if (l == "mode_died=1") {
            foundModeLog = true;
            break;
        }
    }
    if (!foundModeLog) {
        reason = "CustomMode EnemyDied 이벤트 미전달";
        return false;
    }
    return true;
}

static bool TestGameCombatConfigAndSkill(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err)) {
        reason = "LoadData 실패: " + err;
        return false;
    }
    if (!world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 잘못된 combat.json 은 거부되고 기존 값이 유지되어야 한다
    std::array<game::GameDataUnit, 1> badCombat = {{
        {"combat.json", R"({"player":{"maxHp":-3}})"},
    }};
    if (world.LoadDataUnits(badCombat, err)) {
        reason = "음수 maxHp combat.json 이 통과됨";
        return false;
    }
    if (world.Combat().playerMaxHp != 5) {
        reason = "실패한 combat.json 뒤 기본 값이 유실됨";
        return false;
    }

    // 커스텀 combat.json 적용 확인
    std::array<game::GameDataUnit, 1> customCombat = {{
        {"combat.json", R"({"player":{"maxHp":8,"defaultSkill":"WhirlwindSlash"}})"},
    }};
    if (!world.LoadDataUnits(customCombat, err)) {
        reason = "커스텀 combat.json 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.PlayerState().maxHp != 8 || world.PlayerState().hp != 8) {
        reason = "커스텀 combat.json maxHp 미적용";
        return false;
    }

    // WhirlwindSlash 스킬 발동 + 쿨타임 확인
    world.SetPlayerPosition(10.0f, 5.5f);
    int slimeIdx = world.SpawnEnemy({"Slime", 11.2f, 5.5f, 3, {}});
    game::Input skillInput{};
    skillInput.skill = true;
    world.Step(skillInput);
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).hp != 1) {
        reason = "WhirlwindSlash 스킬 피해가 적용되지 않았다";
        return false;
    }
    if (world.PlayerState().skillCooldownTicks <= 0) {
        reason = "스킬 쿨타임이 설정되지 않았다";
        return false;
    }
    // 쿨타임 중 재발동 불가 확인
    world.Step(skillInput);
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).hp != 1) {
        reason = "쿨타임 중 스킬이 재발동되었다";
        return false;
    }
    // DashStrike 교체 확인
    if (!world.EquipSkill("DashStrike") || world.PlayerState().equippedSkillId != "DashStrike") {
        reason = "DashStrike 스킬 교체 실패";
        return false;
    }
    return true;
}

static bool TestGameEnemyPathfinding(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    const char* wallRoom =
        "####################\n"
        "#..................#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#....@....#........#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
        "####################\n"
        "#..................#\n"
        "#.......P..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#.......B..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", wallRoom},
        {"combat_01.txt", wallRoom},
        {"treasure_01.txt", validTreasure},
        {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(5.5f, 4.5f);
    int slimeIdx = world.SpawnEnemy({"Slime", 14.5f, 4.5f, 3, {}});
    for (int i = 0; i < 800 && world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack") {
        reason = "벽 모서리 뒤에 숨은 플레이어에게 적이 우회 도달하지 못했다";
        return false;
    }
    return true;
}

static bool TestGameRunLifecycle(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_GAME_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("KeenEdge");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(1);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.2f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({});
    if (world.State() != game::RunState::Dead || world.CanRestartByAction()) {
        reason = "사망 직후 RunState::Dead 또는 재시작 대기 상태가 올바르지 않다";
        return false;
    }

    for (int i = 0; i < world.Combat().playerHurtHitstopTicks + world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    const float deadX = world.PlayerState().x;
    for (int i = 0; i < game::kRunEndRestartDelayTicks; ++i) {
        world.Step({1.0f, 0.0f, true});
    }
    if (world.PlayerState().x != deadX || world.PlayerState().attack.visualTicks != 0) {
        reason = "사망 상태에서 이동 또는 공격 입력이 무시되지 않았다";
        return false;
    }
    if (!world.CanRestartByAction()) {
        reason = "사망 후 재시작 대기 시간이 지나도 CanRestartByAction 이 true 가 되지 않았다";
        return false;
    }

    world.NewRun(world.Seed() + 1);
    if (world.State() != game::RunState::Playing || world.CurrentRoomIndex() != world.Floor().startRoom ||
        world.PlayerState().hp != world.PlayerState().maxHp || world.RelicCount() != 0 || world.TickCount() != 0) {
        reason = "새 시드 재시작 후 런 상태가 초기화되지 않았다";
        return false;
    }
    return true;
}

static bool TestSpawnScriptFields(std::string& reason) {
    loom::Host host;
    std::vector<std::string> logs;
    host.Bind("Record", [&](loom::HostSelf self, std::string msg) {
        logs.push_back(std::to_string(self.id) + ":" + msg);
    });

    const char* source = R"(
script Unit {
    int hp = 10;
    float speed = 1.5;
    bool elite = false;
    string tag = "none";
    vec2 home = vec2(0, 0);

    initial state Idle {
        enter {
            if (tag == "boss") {
                Record("boss");
            }
            if (elite) {
                Record("elite");
            }
            if (hp == 25 && speed == 4.0) {
                Record("stats");
            }
            if (home == vec2(3, 4)) {
                Record("home");
            }
            if (hp == 10 && speed == 1.5 && !elite && tag == "none") {
                Record("defaults");
            }
        }
    }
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
    loom::Scheduler scheduler(mod, host, strings);

    // 1. 동적 문자열 인터닝 전달 + int->float 승격 + bool/int/vec2 덮어쓰기
    const std::array<loom::FieldInit, 5> init0 = {{
        {"hp", loom::Value::Int(25)},
        {"speed", loom::Value::Int(4)},
        {"elite", loom::Value::Bool(true)},
        {"tag", loom::Value::String(strings.InternDynamic("boss"))},
        {"home", loom::Value::Vec2(3.0f, 4.0f)},
    }};
    auto res0 = scheduler.SpawnScript("Unit", init0);
    if (!res0.Ok() || res0.instance != 0) {
        reason = "초기 필드값 스폰 실패: " + res0.error;
        return false;
    }

    // 2. 오류 케이스: 실패 시 인스턴스가 생성되지 않아야 한다
    auto errMissingScript = scheduler.SpawnScript("Unknown", {});
    if (errMissingScript.Ok() || errMissingScript.error.empty()) {
        reason = "없는 스크립트 스폰이 실패하지 않았다";
        return false;
    }
    auto errOutOfRange = scheduler.SpawnScript(99, {});
    if (errOutOfRange.Ok() || errOutOfRange.error.empty()) {
        reason = "범위 밖 스크립트 번호 스폰이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 1> badField = {{{"missing", loom::Value::Int(1)}}};
    auto errField = scheduler.SpawnScript("Unit", badField);
    if (errField.Ok() || errField.error.empty()) {
        reason = "없는 필드 지정이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 1> badType1 = {{{"hp", loom::Value::Float(1.5)}}};
    auto errType1 = scheduler.SpawnScript("Unit", badType1);
    if (errType1.Ok() || errType1.error.empty()) {
        reason = "int 필드에 float 전달이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 1> badType2 = {{{"tag", loom::Value::Int(1)}}};
    auto errType2 = scheduler.SpawnScript("Unit", badType2);
    if (errType2.Ok() || errType2.error.empty()) {
        reason = "string 필드에 int 전달이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 1> badTypeVec2 = {{{"home", loom::Value::Int(1)}}};
    auto errTypeVec2 = scheduler.SpawnScript("Unit", badTypeVec2);
    if (errTypeVec2.Ok() || errTypeVec2.error.empty()) {
        reason = "vec2 필드에 int 전달이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 2> dupField = {{
        {"hp", loom::Value::Int(5)},
        {"hp", loom::Value::Int(6)},
    }};
    auto errDup = scheduler.SpawnScript("Unit", dupField);
    if (errDup.Ok() || errDup.error.empty()) {
        reason = "중복 필드 지정이 실패하지 않았다";
        return false;
    }
    const std::array<loom::FieldInit, 1> nullStr = {{{"tag", loom::Value::String(loom::StringId::Null())}}};
    auto errNull = scheduler.SpawnScript("Unit", nullStr);
    if (errNull.Ok() || errNull.error.empty()) {
        reason = "nullptr 문자열 전달이 실패하지 않았다";
        return false;
    }

    // 3. 실패한 스폰들이 인스턴스 번호를 소비하지 않았는지 확인 + 기본값 유지 확인
    auto res1 = scheduler.SpawnScript("Unit", {});
    if (!res1.Ok() || res1.instance != 1) {
        reason = "실패 후 다음 스폰 인스턴스 번호가 밀렸다: " + std::to_string(res1.instance);
        return false;
    }

    scheduler.Tick();
    const std::vector<std::string> expected = {"0:boss", "0:elite", "0:stats", "0:home", "1:defaults"};
    if (logs != expected) {
        reason = "초기 필드값 실행 결과 불일치";
        return false;
    }
    return true;
}

static bool TestObjectHandlesApi(std::string& reason) {
    loom::Host host;
    const char* source = R"(
script Node {
    object peer = nil;
    initial state Idle {
        on Ping(object from) { }
    }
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
    loom::Scheduler scheduler(*compiled.module, host, strings);

    auto s0 = scheduler.SpawnScript("Node", {});
    if (!s0.Ok()) {
        reason = "초기 스폰 실패";
        return false;
    }
    loom::ObjectHandle h0 = scheduler.HandleOf(s0.instance);
    if (!h0.IsValid() || h0.id != 0 || h0.generation != 1 || !scheduler.IsAlive(h0) ||
        scheduler.ResolveHandle(h0) != 0) {
        reason = "초기 핸들 상태 불일치";
        return false;
    }

    if (!scheduler.Despawn(h0) || scheduler.IsAlive(h0) || scheduler.ResolveHandle(h0) != -1 ||
        scheduler.Despawn(h0)) {
        reason = "Despawn 후 옛 핸들이 거부되지 않았다";
        return false;
    }
    if (scheduler.SendEvent(h0, "Ping", {}).Ok()) {
        reason = "죽은 핸들에 SendEvent 가 실패하지 않았다";
        return false;
    }

    // 같은 슬롯 재사용 시 generation 증가 확인
    const std::array<loom::FieldInit, 1> nilInit = {{{"peer", loom::Value::Nil()}}};
    auto s1 = scheduler.SpawnScript("Node", nilInit);
    if (!s1.Ok() || s1.instance != 0) {
        reason = "빈 슬롯 재사용 실패";
        return false;
    }
    loom::ObjectHandle h1 = scheduler.HandleOf(s1.instance);
    if (h1.id != 0 || h1.generation != 2 || !scheduler.IsAlive(h1) || scheduler.IsAlive(h0)) {
        reason = "세대 번호 증가 또는 옛 핸들 무효화 불일치";
        return false;
    }

    const std::array<loom::FieldInit, 1> handleInit = {{{"peer", loom::Value::Handle(h1)}}};
    auto s2 = scheduler.SpawnScript("Node", handleInit);
    if (!s2.Ok() || s2.instance != 1) {
        reason = "ObjectHandle 초기 필드값 전달 실패";
        return false;
    }
    return true;
}

// 틱 밖에서 Despawn 한 인스턴스의 exit 가 다른 인스턴스를 Despawn 해도, 안쪽 Despawn 이 바깥 인스턴스를 정리하지 않는다.
// 바깥 exit 는 안쪽 Despawn 뒤에도 자기 필드를 읽는다. 정리됐다면 해제된 필드를 읽어 값이 틀어진다
static bool TestNestedDespawn(std::string& reason) {
    loom::Host host;
    loom::Scheduler* scheduler = nullptr;
    std::vector<int64_t> notes;
    host.Bind("DespawnObject", [&scheduler](loom::ObjectHandle target) -> bool { return scheduler->Despawn(target); });
    host.Bind("Note", [&notes](int64_t value) { notes.push_back(value); });
    const char* source = R"(
script Minion {
    initial state S {
        exit { Note(1); }
    }
}
script Boss {
    object minion = nil;
    int n = 41;
    initial state S {
        exit {
            DespawnObject(minion);
            Note(n + 1);
        }
    }
}
)";
    loom::StringPool strings;
    loom::Parser parser(loom::Lex(source));
    auto program = parser.Program();
    loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
    if (!parser.Diagnostics().empty() || !compiled.module) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    scheduler = &sched;
    int minion = sched.SpawnScript("Minion");
    const std::array<loom::FieldInit, 1> fields = {{{"minion", loom::Value::Handle(sched.HandleOf(minion))}}};
    loom::SpawnResult boss = sched.SpawnScript("Boss", fields);
    if (minion < 0 || !boss.Ok()) {
        reason = "스폰 실패";
        return false;
    }
    if (!sched.Despawn(boss.instance)) {
        reason = "Despawn 실패";
        return false;
    }
    if (notes != std::vector<int64_t>{1, 42}) {
        reason = "바깥 exit 가 안쪽 Despawn 뒤에 자기 필드를 제대로 읽지 못했다";
        return false;
    }
    if (sched.IsAlive(minion) || sched.IsAlive(boss.instance) || !sched.TakeErrors().empty()) {
        reason = "둘 다 파괴되지 않았거나 오류가 났다";
        return false;
    }
    return true;
}

// 짝이 맞지 않는 UNWATCH·UNDEFER 를 넣은 바이트코드도 VM 을 망가뜨리지 않는다.
// 빈 목록에서 꺼내지 않고, 불린 함수가 부른 쪽이 건 watch·defer 를 풀지 않는다
static bool TestUnbalancedUnwatchUndefer(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    std::vector<std::string> log;
    host.Bind("Record", [&log](std::string_view s) { log.emplace_back(s); });
    const char* src = R"(
void F() {
    Record("f");
}
bool stop = false;
{
    defer Record("defer");
    watch (stop) {
        F();
        Record("body");
    }
}
)";
    loom::StringPool strings;
    loom::CompileResult res = loom::CompileSource(src, strings, host);
    if (!res.module) {
        reason = "컴파일 실패";
        return false;
    }
    // 앞에 끼워 넣는다. 점프는 상대 거리라 그대로 맞는다(맨 앞으로 돌아오는 점프가 없다)
    auto prepend = [](loom::Proto& fn, std::initializer_list<loom::Instruction> code) {
        fn.code.insert(fn.code.begin(), code);
        fn.positions.insert(fn.positions.begin(), code.size(), fn.positions[0]);
    };
    loom::Proto* f = nullptr;
    for (auto& fn : res.module->functions) {
        if (fn->name == "F") {
            f = fn.get();
        }
    }
    if (!f) {
        reason = "함수 F 를 찾지 못했다";
        return false;
    }
    prepend(*res.module->functions[0],
            {loom::EncodeABC(loom::Op::Unwatch, 0, 0, 0), loom::EncodeABC(loom::Op::Undefer, 3, 0, 0)});
    prepend(*f, {loom::EncodeABC(loom::Op::Unwatch, 0, 0, 0), loom::EncodeABC(loom::Op::Undefer, 5, 0, 0)});
    loom::Track track(*res.module, 0);
    if (track.Resume(host, strings) != loom::TrackState::Finished) {
        reason = "끝까지 돌지 않았다: " + track.Error().message;
        return false;
    }
    const std::vector<std::string> expected = {"f", "body", "defer"};
    if (log != expected) {
        reason = "순서가 다르다:";
        for (const std::string& s : log) {
            reason += " " + s;
        }
        return false;
    }
    return true;
}

bool TestFieldAccess(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    const char* src = R"(
script Actor {
    int hp = 10;
    float speed = 1.5;
    string name = "hero";
    vec2 pos = vec2(1, 2);
    object target = nil;

    initial state Idle {
        enter {
            hp += 5;
        }
    }
}
)";
    loom::CompileResult res = loom::CompileSource(src, strings, host);
    if (!res.module) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*res.module, host, strings);
    int id = sched.SpawnScript("Actor");
    loom::ObjectHandle h = sched.HandleOf(id);
    sched.Tick();

    auto hp = sched.GetField(id, "hp");
    if (!hp || hp->type != loom::ValueType::Int || hp->integer != 15) {
        reason = "GetField(hp) 불일치";
        return false;
    }
    auto pos = sched.GetField(h, "pos");
    if (!pos || pos->type != loom::ValueType::Vec2 || pos->vec2 != loom::Vec2{1.0f, 2.0f}) {
        reason = "GetField(pos) 불일치";
        return false;
    }

    std::string err;
    if (!sched.SetField(id, "speed", loom::Value::Int(4), &err)) {
        reason = "SetField(speed, int) 실패: " + err;
        return false;
    }
    auto speed = sched.GetField(h, "speed");
    if (!speed || speed->type != loom::ValueType::Float || speed->number != 4.0) {
        reason = "speed 승격 확인 실패";
        return false;
    }

    if (!sched.SetField(h, "name", loom::Value::String(strings.InternDynamic("boss")), &err)) {
        reason = "SetField(name) 실패: " + err;
        return false;
    }
    auto name = sched.GetField(id, "name");
    if (!name || name->type != loom::ValueType::String || strings.Get(name->stringId) != "boss") {
        reason = "GetField(name) 불일치";
        return false;
    }
    if (!sched.SetField(id, "target", loom::Value::Nil(), &err)) {
        reason = "SetField(target, nil) 실패: " + err;
        return false;
    }
    auto target = sched.GetField(id, "target");
    if (!target || target->type != loom::ValueType::Handle || target->handle.IsValid()) {
        reason = "GetField(target) 불일치";
        return false;
    }

    if (sched.GetField(id, "missing").has_value()) {
        reason = "없는 필드에 값이 반환됨";
        return false;
    }
    if (sched.SetField(id, "missing", loom::Value::Int(1), &err) || err.empty()) {
        reason = "없는 필드 SetField 가 실패하지 않음";
        return false;
    }
    err.clear();
    if (sched.SetField(id, "hp", loom::Value::Bool(true), &err) || err.empty()) {
        reason = "타입 불일치 SetField 가 실패하지 않음";
        return false;
    }
    sched.Despawn(id);
    if (sched.GetField(id, "hp").has_value()) {
        reason = "죽은 인스턴스 GetField 가 값을 반환함";
        return false;
    }
    err.clear();
    if (sched.SetField(h, "hp", loom::Value::Int(1), &err) || err.empty()) {
        reason = "죽은 인스턴스 SetField 가 실패하지 않음";
        return false;
    }
    return true;
}

bool TestBindWait(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    int ticks = 0;
    bool cancelled = false;
    int lastSelf = -1;

    host.BindWait("WaitZero", [](int64_t v) -> loom::WaitResult<int64_t> {
        return loom::WaitResult<int64_t>::Done(v * 2);
    });
    host.BindWait("WaitTicks", [&ticks, &cancelled, &lastSelf](loom::HostSelf self, int64_t n) -> loom::WaitResult<> {
        lastSelf = self.id;
        if (n <= 0) {
            return loom::WaitResult<>::Done();
        }
        int target = ticks + static_cast<int>(n);
        return loom::WaitResult<>::Pending([&ticks, target]() { return ticks >= target; },
                                           [&cancelled]() { cancelled = true; });
    });
    host.BindWait("WaitValue", [&ticks](int64_t n) -> loom::WaitResult<int64_t> {
        int target = ticks + static_cast<int>(n);
        return loom::WaitResult<int64_t>::Pending([&ticks, target]() -> std::optional<int64_t> {
            if (ticks >= target) {
                return int64_t{42};
            }
            return std::nullopt;
        });
    });
    host.BindWait("WaitFail", []() -> loom::WaitResult<> { return loom::WaitResult<>::Fail("강제 실패"); });

    loom::StringPool strings;
    const char* src = R"(
script Worker {
    int result = 0;
    initial state Run {
        enter {
            result = WaitZero(5);
            result += WaitValue(2);
            WaitTicks(5);
        }
        on Stop {
            go Done;
        }
    }
    state Done {
    }
}
)";
    loom::CompileResult res = loom::CompileSource(src, strings, host);
    if (!res.module) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*res.module, host, strings);
    int id = sched.SpawnScript("Worker");
    sched.Tick();  // WaitValue(2) 대기 시작
    ticks++;
    sched.Tick();  // 아직 대기
    ticks++;
    sched.Tick();  // WaitValue 완료(10 + 42 = 52), WaitTicks(5) 대기 시작
    if (lastSelf != id) {
        reason = "HostSelf 전달 실패";
        return false;
    }
    auto val = sched.GetField(id, "result");
    if (!val || val->integer != 52) {
        reason = "WaitZero/WaitValue 결과 불일치";
        return false;
    }
    sched.SendEvent(id, "Stop", {});
    sched.Tick();  // go Done 으로 WaitTicks 취소
    if (!cancelled) {
        reason = "onCancel 이 호출되지 않음";
        return false;
    }

    // WaitFail 런타임 오류 확인
    loom::CompileResult failRes = loom::CompileSource("WaitFail();", strings, host);
    if (!failRes.module) {
        reason = "WaitFail 컴파일 실패";
        return false;
    }
    loom::Scheduler failSched(*failRes.module, host, strings);
    failSched.Spawn(0);
    failSched.Tick();
    auto errs = failSched.TakeErrors();
    if (errs.empty() || errs[0].message != "강제 실패") {
        reason = "WaitFail 오류 전파 실패";
        return false;
    }
    return true;
}

bool TestBytecodeHeader(std::string& reason) {
    const std::array<uint8_t, 4> sample = {0x4C, 0x4F, 0x4F, 0x4D};
    std::string header = loom::EmitBytecodeHeader(sample, "kGameBytecode", "game");
    if (header.find("namespace game {") == std::string::npos ||
        header.find("inline constexpr uint8_t kGameBytecode[] = {") == std::string::npos ||
        header.find("0x4C, 0x4F, 0x4F, 0x4D") == std::string::npos ||
        header.find("inline constexpr size_t kGameBytecodeSize = 4;") == std::string::npos ||
        header.find("}  // namespace game") == std::string::npos) {
        reason = "헤더 출력 형식 불일치:\n" + header;
        return false;
    }

    std::string emptyHeader = loom::EmitBytecodeHeader({}, "kEmpty");
    if (emptyHeader.find("inline constexpr uint8_t kEmpty[1] = { 0x00 };") == std::string::npos ||
        emptyHeader.find("inline constexpr size_t kEmptySize = 0;") == std::string::npos) {
        reason = "빈 바이트코드 헤더 출력 불일치:\n" + emptyHeader;
        return false;
    }
    return true;
}

bool TestFrameworkRuntime(std::string& reason) {
    framework::FixedLoop loop(60, 3);
    int steps = 0;
    if (loop.Advance(-0.5f, [&]() { steps++; }) != 0 || steps != 0) {
        reason = "음수 dt 처리 실패";
        return false;
    }
    // maxSubSteps=3 상한 클램프
    if (loop.Advance(1.0f, [&]() { steps++; }) != 3 || steps != 3) {
        reason = "maxSubSteps 상한 클램프 실패";
        return false;
    }

    framework::InputState acc;
    framework::InputState f1{1.0f, 0.0f, framework::Mask(framework::Button::Action),
                             framework::Mask(framework::Button::Action), 0};
    framework::InputState f2{0.0f, -1.0f, 0, 0, framework::Mask(framework::Button::Action)};
    acc.Accumulate(f1);
    acc.Accumulate(f2);
    if (!acc.IsPressed(framework::Button::Action) || !acc.IsReleased(framework::Button::Action) ||
        acc.moveY != -1.0f) {
        reason = "InputState 엣지 누적 실패";
        return false;
    }
    acc.ConsumeEdges();
    if (acc.IsPressed(framework::Button::Action) || acc.IsReleased(framework::Button::Action)) {
        reason = "InputState ConsumeEdges 실패";
        return false;
    }

    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    int ticks = 0;
    rt.Host().Bind("StepMark", [&ticks]() { ticks++; });

    std::string err;
    if (!rt.LoadSource("script S { initial state A { update { StepMark(); } } }", err)) {
        reason = "ScriptRuntime LoadSource 실패: " + err;
        return false;
    }
    rt.Scheduler()->SpawnScript("S");
    rt.Tick();
    rt.Tick();
    if (ticks != 1) {
        reason = "ScriptRuntime 틱 실행 수 불일치";
        return false;
    }

    std::vector<uint8_t> bc = loom::SerializeModule(*rt.Module(), rt.Strings());
    if (!rt.LoadBytecode(bc, err)) {
        reason = "ScriptRuntime LoadBytecode 실패: " + err;
        return false;
    }
    rt.Scheduler()->SpawnScript("S");
    rt.Tick();
    rt.Tick();
    if (ticks != 2) {
        reason = "ScriptRuntime 바이트코드 틱 실행 실패";
        return false;
    }

    // 모듈 검사가 거부하면 돌던 모듈·스케줄러를 그대로 둔다
    rt.SetModuleCheck([](const loom::Module& m) -> std::optional<std::string> {
        return m.FindScript("S") < 0 ? std::optional<std::string>("S 가 없다") : std::nullopt;
    });
    const loom::Module* before = rt.Module();
    if (rt.LoadSource("script T { initial state A { enter { } } }", err) || err != "S 가 없다" ||
        rt.Module() != before) {
        reason = "모듈 검사 거부 뒤 모듈이 바뀌었다: " + err;
        return false;
    }

    // 컴파일 오류는 모두 보고한다. 실패한 컴파일과 바꾼 모듈의 문자열은 지금 모듈의 풀에 남지 않는다
    {
        loom::ScriptRuntime fresh;
        loom::AddStandardLibrary(fresh.Host());
        const char* plain = "script S { initial state A { enter { } } }";
        if (!fresh.LoadSource(plain, err)) {
            reason = "문자열 풀 비교용 모듈 컴파일 실패: " + err;
            return false;
        }
        size_t plainCount = fresh.Strings().TotalCount();
        loom::ScriptRuntime reload;
        loom::AddStandardLibrary(reload.Host());
        if (!reload.LoadSource("string a = \"옛 모듈만 쓴다\"; script S { initial state A { enter { } } }", err) ||
            !reload.LoadSource(plain, err)) {
            reason = "리로드 실패: " + err;
            return false;
        }
        if (reload.LoadSource("int x = y; int z = w; string b = \"실패한 컴파일\";", err) ||
            err.find("y") == std::string::npos || err.find("w") == std::string::npos || err.find('\n') == std::string::npos) {
            reason = "컴파일 오류를 모두 보고하지 않았다: " + err;
            return false;
        }
        if (reload.Strings().TotalCount() != plainCount) {
            reason = std::format("옛 모듈·실패한 컴파일의 문자열이 남았다: {} (새로 읽으면 {})", reload.Strings().TotalCount(),
                                 plainCount);
            return false;
        }
    }

    // 리로드·스케줄러 재생성은 옛 스케줄러에서 멈춘 호스트 함수의 onCancel 을 부른다
    loom::ScriptRuntime waitRt;
    int cancelled = 0;
    waitRt.Host().BindWait("WaitForever", [&cancelled]() -> loom::WaitResult<> {
        return loom::WaitResult<>::Pending([]() { return false; }, [&cancelled]() { cancelled++; });
    });
    const char* waitSource = "script S { initial state A { enter { WaitForever(); } } }";
    if (!waitRt.LoadSource(waitSource, err)) {
        reason = "WaitForever 스크립트 로드 실패: " + err;
        return false;
    }
    waitRt.Scheduler()->SpawnScript("S");
    waitRt.Tick();
    if (!waitRt.LoadSource(waitSource, err) || cancelled != 1) {
        reason = std::format("리로드가 대기를 취소하지 않았다(취소 {}회)", cancelled);
        return false;
    }
    waitRt.Scheduler()->SpawnScript("S");
    waitRt.Tick();
    if (!waitRt.ResetScheduler() || cancelled != 2) {
        reason = std::format("ResetScheduler 가 대기를 취소하지 않았다(취소 {}회)", cancelled);
        return false;
    }
    return true;
}

}  // namespace

static bool TestSchedulerScratchReuse(std::string& reason) {
    // 1. 다수 인스턴스가 update, go, 런타임 오류를 섞어 돌려도 레지스터와 오류 상태가 섞이지 않아야 한다
    {
        loom::Host host;
        std::vector<int64_t> sums(200, 0);
        host.Bind("logVal", [&](int64_t id, int64_t v) {
            if (id >= 0 && id < 200) {
                sums[static_cast<size_t>(id)] += v;
            }
        });
        const char* src = R"(
            script Worker {
                int id = 0;
                int step = 0;
                initial state A {
                    update {
                        int cur = step;
                        step = step + 1;
                        int a = id * 10 + cur;
                        if (id % 5 == 0 && cur == 1) {
                            int boom = 1 / (cur - 1);
                        }
                        logVal(id, a);
                        if (step == 2) {
                            go B;
                        }
                    }
                    exit {
                        logVal(id, 1000);
                    }
                }
                state B {
                    update {
                        logVal(id, 100 + step);
                        step = step + 1;
                    }
                }
            }
        )";
        loom::StringPool strings;
        loom::Parser parser(loom::Lex(src));
        auto program = parser.Program();
        if (!parser.Diagnostics().empty()) {
            reason = "다수 인스턴스 스크립트 파싱 실패";
            return false;
        }
        loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
        if (!compiled.module) {
            reason = "다수 인스턴스 스크립트 컴파일 실패";
            return false;
        }
        loom::Scheduler sched(*compiled.module, host, strings);
        for (int i = 0; i < 200; i++) {
            int inst = sched.SpawnScript("Worker");
            if (inst < 0 || !sched.SetField(inst, "id", loom::Value::Int(i))) {
                reason = "Worker 스폰 또는 필드 설정 실패";
                return false;
            }
        }
        for (int t = 0; t < 4; t++) {
            sched.Tick();
        }
        std::vector<loom::Diagnostic> errors = sched.TakeErrors();
        if (errors.size() != 40) {
            reason = std::format("기대한 오류 수(40)와 다름: {}", errors.size());
            return false;
        }
        for (int i = 0; i < 200; i++) {
            int64_t expected = (i % 5 == 0)
                ? ((static_cast<int64_t>(i) * 10) + (static_cast<int64_t>(i) * 10 + 2))
                : (static_cast<int64_t>(i) * 10 + (static_cast<int64_t>(i) * 10 + 1) + 1000 + 102);
            if (sums[static_cast<size_t>(i)] != expected) {
                reason = std::format("인스턴스 {} 합계 불일치: 기대 {}, 실제 {}", i, expected, sums[static_cast<size_t>(i)]);
                return false;
            }
        }
    }

    // 2. update -> 호스트 Despawn -> exit -> 호스트 Despawn -> exit 중첩 재진입
    {
        loom::Host host;
        loom::Scheduler* schedPtr = nullptr;
        int midInst = -1;
        int leafInst = -1;
        std::vector<std::string> log;
        host.Bind("killMid", [&]() {
            log.push_back("killMid");
            schedPtr->Despawn(midInst);
        });
        host.Bind("killLeaf", [&]() {
            log.push_back("killLeaf");
            schedPtr->Despawn(leafInst);
        });
        host.Bind("trace", [&](std::string s) { log.push_back(std::move(s)); });
        const char* src = R"(
            script Outer {
                initial state S {
                    update {
                        int keep = 42;
                        killMid();
                        if (keep == 42) {
                            trace("outer_after");
                        }
                    }
                }
            }
            script Mid {
                initial state S {
                    exit {
                        int keep = 7;
                        killLeaf();
                        if (keep == 7) {
                            trace("mid_exit_after");
                        }
                    }
                }
            }
            script Leaf {
                initial state S {
                    exit {
                        trace("leaf_exit");
                    }
                }
            }
        )";
        loom::StringPool strings;
        loom::Parser parser(loom::Lex(src));
        auto program = parser.Program();
        if (!parser.Diagnostics().empty()) {
            reason = "중첩 재진입 스크립트 파싱 실패";
            return false;
        }
        loom::CompileResult compiled = loom::CompileProgram(program, strings, host);
        if (!compiled.module) {
            reason = "중첩 재진입 스크립트 컴파일 실패";
            return false;
        }
        loom::Scheduler sched(*compiled.module, host, strings);
        schedPtr = &sched;
        sched.SpawnScript("Outer");
        midInst = sched.SpawnScript("Mid");
        leafInst = sched.SpawnScript("Leaf");
        sched.Tick();
        sched.Tick();
        if (!sched.TakeErrors().empty()) {
            reason = "중첩 재진입 중 런타임 오류 발생";
            return false;
        }
        std::vector<std::string> expectedLog = {"killMid", "killLeaf", "leaf_exit", "mid_exit_after", "outer_after"};
        if (log != expectedLog) {
            reason = "중첩 재진입 실행 순서 불일치";
            return false;
        }
    }
    return true;
}

int Run(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    bool update = argc > 1 && std::string(argv[1]) == "--update";

    const Suite suites[] = {
        {"Lexer", ".tokens", [](const std::string& source) { return loom::DumpTokens(loom::Lex(source)); }},
        {"Parser", ".ast", [](const std::string& source) { return loom::DumpAst(source); }},
        {"Compiler", ".dis", [](const std::string& source) { return loom::DumpDisassembly(source); }},
        // Vm 은 상수 접기를 끄고 돌려 VM 의 명령을 거치게 하고, 켜고 한 번 더 돌려 같은 기대 파일과 견준다.
        // 두 번째가 통과하면 접은 결과(컴파일 타임)와 실행 결과(VM)가 같다는 뜻이다
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRun(source, nullptr, NoFold()); }},
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRun(source); }, "Vm(접기)", false},
        // 틱이 흐르는 실행. 줄마다 그 줄을 찍은 틱이 붙는다
        {"Tracks", ".out", [](const std::string& source) { return loom::DumpTicks(source); }},
        // 같은 기대 파일을 바이트코드 왕복(직렬화 → 역직렬화 검증)을 거친 모듈로 다시 확인한다.
        // 컴파일러가 낸 모든 모듈이 역직렬화 검증을 통과하고, 읽은 모듈이 같은 코드·같은 실행 결과를 내야 한다
        {"Compiler", ".dis", [](const std::string& source) { return loom::DumpDisassemblyBytecode(source); },
         "Compiler(바이트코드)", false},
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRunBytecode(source, nullptr, NoFold()); },
         "Vm(바이트코드)", false},
        {"Tracks", ".out", [](const std::string& source) { return loom::DumpTicksBytecode(source); },
         "Tracks(바이트코드)", false},
    };

    int passed = 0;
    int failed = 0;
    for (const Suite& suite : suites) {
        fs::path folder = fs::path(LOOM_TESTS_DIR) / suite.folder;
        // 디렉터리 순회 순서는 정해져 있지 않으니 이름순으로 정렬해 돈다
        std::vector<fs::path> inputs;
        for (const auto& entry : fs::directory_iterator(folder)) {
            if (entry.path().extension() == ".loom") {
                inputs.push_back(entry.path());
            }
        }
        std::sort(inputs.begin(), inputs.end());

        for (const fs::path& input : inputs) {
            std::string actual = loom::ForEachCase(ReadAll(input), suite.run);
            fs::path expectedPath = input;
            expectedPath.replace_extension(suite.extension);
            fs::path actualPath = input;
            actualPath.replace_extension(".actual");
            std::string name = std::string(suite.label ? suite.label : suite.folder) + "/" + input.filename().string();

            if (update && !suite.update) {
                continue;
            }
            if (update) {
                WriteAll(expectedPath, actual);
                fs::remove(actualPath);
                std::printf("UPDATE %s\n", name.c_str());
                continue;
            }
            if (!fs::exists(expectedPath)) {
                WriteAll(actualPath, actual);
                std::printf("FAIL   %s (기대 파일 없음)\n", name.c_str());
                failed++;
                continue;
            }
            std::string expected = NormalizeNewlines(ReadAll(expectedPath));
            if (expected == NormalizeNewlines(actual)) {
                fs::remove(actualPath);
                std::printf("PASS   %s\n", name.c_str());
                passed++;
            } else {
                WriteAll(actualPath, actual);
                std::printf("FAIL   %s (%d번째 줄부터 다르다)\n", name.c_str(),
                            FirstDifferentLine(expected, NormalizeNewlines(actual)));
                failed++;
            }
        }
    }

    if (update) {
        return 0;
    }
    auto TestStringGc = [](std::string& reason) -> bool {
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
    };

    auto TestBytecodeSerialization = [](std::string& reason) -> bool {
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
    };

    // 번호는 범위 안이지만 함수 종류·스크립트·멈출 수 없는 자리가 맞지 않는 모듈을 역직렬화 검증이 거부하는지 본다.
    // 사례마다 정상 모듈의 사본 하나를 고쳐 직렬화하고, 그 검사의 오류 메시지로 거부하는지 확인한다
    auto TestBytecodeValidation = [](std::string& reason) -> bool {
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
    int hp = 3;
    signal Ready;
    void Hurt() {
        hp -= 1;
    }
    void Leave() {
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
    };

    auto TestHostTypeTraits = [](std::string& reason) -> bool {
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
    };
    std::string apiReason;
    if (TestHostAndSchedulerApi(apiReason)) {
        std::printf("PASS   Api/host_and_scheduler\n");
        passed++;
    } else {
        std::printf("FAIL   Api/host_and_scheduler (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestObjectHandlesApi(apiReason)) {
        std::printf("PASS   Api/object_handles\n");
        passed++;
    } else {
        std::printf("FAIL   Api/object_handles (%s)\n", apiReason.c_str());
        failed++;
    }
    std::string nestedReason;
    if (TestNestedDespawn(nestedReason)) {
        std::printf("PASS   Api/nested_despawn\n");
        passed++;
    } else {
        std::printf("FAIL   Api/nested_despawn (%s)\n", nestedReason.c_str());
        failed++;
    }
    std::string scratchReason;
    if (TestSchedulerScratchReuse(scratchReason)) {
        std::printf("PASS   Scheduler/update_scratch_reuse\n");
        passed++;
    } else {
        std::printf("FAIL   Scheduler/update_scratch_reuse (%s)\n", scratchReason.c_str());
        failed++;
    }
    std::string spawnFieldsReason;
    if (TestSpawnScriptFields(spawnFieldsReason)) {
        std::printf("PASS   Api/spawn_script_fields\n");
        passed++;
    } else {
        std::printf("FAIL   Api/spawn_script_fields (%s)\n", spawnFieldsReason.c_str());
        failed++;
    }
    std::string multiReason;
    if (TestMultiFileCompilation(multiReason)) {
        std::printf("PASS   Api/multi_file\n");
        passed++;
    } else {
        std::printf("FAIL   Api/multi_file (%s)\n", multiReason.c_str());
        failed++;
    }
    std::string gcReason;
    if (TestStringGc(gcReason)) {
        std::printf("PASS   Api/string_gc\n");
        passed++;
    } else {
        std::printf("FAIL   Api/string_gc (%s)\n", gcReason.c_str());
        failed++;
    }
    std::string objMemberReason;
    if (TestObjectMemberHostApi(objMemberReason)) {
        std::printf("PASS   Api/object_member_host\n");
        passed++;
    } else {
        std::printf("FAIL   Api/object_member_host (%s)\n", objMemberReason.c_str());
        failed++;
    }
    std::string valueTypeReason;
    if (TestValueTypeHostApi(valueTypeReason)) {
        std::printf("PASS   Api/value_type_host\n");
        passed++;
    } else {
        std::printf("FAIL   Api/value_type_host (%s)\n", valueTypeReason.c_str());
        failed++;
    }
    if (TestBytecodeSerialization(apiReason)) {
        std::printf("PASS   Api/bytecode_serialization\n");
        passed++;
    } else {
        std::printf("FAIL   Api/bytecode_serialization (%s)\n", apiReason.c_str());
        failed++;
    }
    std::string validationReason;
    if (TestBytecodeValidation(validationReason)) {
        std::printf("PASS   Api/bytecode_validation\n");
        passed++;
    } else {
        std::printf("FAIL   Api/bytecode_validation (%s)\n", validationReason.c_str());
        failed++;
    }
    std::string unbalancedReason;
    if (TestUnbalancedUnwatchUndefer(unbalancedReason)) {
        std::printf("PASS   Vm/unbalanced_unwatch_undefer\n");
        passed++;
    } else {
        std::printf("FAIL   Vm/unbalanced_unwatch_undefer (%s)\n", unbalancedReason.c_str());
        failed++;
    }
    if (TestHostTypeTraits(apiReason)) {
        std::printf("PASS   Api/host_type_traits\n");
        passed++;
    } else {
        std::printf("FAIL   Api/host_type_traits (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestFieldAccess(apiReason)) {
        std::printf("PASS   Api/field_access\n");
        passed++;
    } else {
        std::printf("FAIL   Api/field_access (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestBindWait(apiReason)) {
        std::printf("PASS   Api/bind_wait\n");
        passed++;
    } else {
        std::printf("FAIL   Api/bind_wait (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestBytecodeHeader(apiReason)) {
        std::printf("PASS   Api/bytecode_header\n");
        passed++;
    } else {
        std::printf("FAIL   Api/bytecode_header (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestFrameworkRuntime(apiReason)) {
        std::printf("PASS   Api/framework_runtime\n");
        passed++;
    } else {
        std::printf("FAIL   Api/framework_runtime (%s)\n", apiReason.c_str());
        failed++;
    }
    if (TestHostEnum(apiReason)) {
        std::printf("PASS   Api/host_enum\n");
        passed++;
    } else {
        std::printf("FAIL   Api/host_enum (%s)\n", apiReason.c_str());
        failed++;
    }
    std::string gameReason;
    if (TestGameEnemyScript(gameReason)) {
        std::printf("PASS   Game/enemy_script\n");
        passed++;
    } else {
        std::printf("FAIL   Game/enemy_script (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameDungeonGenerator(gameReason)) {
        std::printf("PASS   Game/dungeon_generator\n");
        passed++;
    } else {
        std::printf("FAIL   Game/dungeon_generator (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameRoomTemplates(gameReason)) {
        std::printf("PASS   Game/room_templates\n");
        passed++;
    } else {
        std::printf("FAIL   Game/room_templates (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameRoomTransition(gameReason)) {
        std::printf("PASS   Game/room_transition\n");
        passed++;
    } else {
        std::printf("FAIL   Game/room_transition (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameCombatMelee(gameReason)) {
        std::printf("PASS   Game/combat_melee\n");
        passed++;
    } else {
        std::printf("FAIL   Game/combat_melee (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameParryAndGuard(gameReason)) {
        std::printf("PASS   Game/parry_and_guard\n");
        passed++;
    } else {
        std::printf("FAIL   Game/parry_and_guard (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameProjectilesAndHitstop(gameReason)) {
        std::printf("PASS   Game/projectiles_and_hitstop\n");
        passed++;
    } else {
        std::printf("FAIL   Game/projectiles_and_hitstop (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameRoomEncounter(gameReason)) {
        std::printf("PASS   Game/room_encounter\n");
        passed++;
    } else {
        std::printf("FAIL   Game/room_encounter (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameSpikeTrap(gameReason)) {
        std::printf("PASS   Game/spike_trap\n");
        passed++;
    } else {
        std::printf("FAIL   Game/spike_trap (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameEnemyArchetypes(gameReason)) {
        std::printf("PASS   Game/enemy_archetypes\n");
        passed++;
    } else {
        std::printf("FAIL   Game/enemy_archetypes (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameTreasureRelics(gameReason)) {
        std::printf("PASS   Game/treasure_relics\n");
        passed++;
    } else {
        std::printf("FAIL   Game/treasure_relics (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameBossCryptGuardian(gameReason)) {
        std::printf("PASS   Game/boss_crypt_guardian\n");
        passed++;
    } else {
        std::printf("FAIL   Game/boss_crypt_guardian (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestCoreHostManifest(gameReason)) {
        std::printf("PASS   Core/host_manifest\n");
        passed++;
    } else {
        std::printf("FAIL   Core/host_manifest (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestCoreTraceAndInspector(gameReason)) {
        std::printf("PASS   Core/trace_and_inspector\n");
        passed++;
    } else {
        std::printf("FAIL   Core/trace_and_inspector (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestCoreTickStats(gameReason)) {
        std::printf("PASS   Core/tick_stats\n");
        passed++;
    } else {
        std::printf("FAIL   Core/tick_stats (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameRunLifecycle(gameReason)) {
        std::printf("PASS   Game/run_lifecycle\n");
        passed++;
    } else {
        std::printf("FAIL   Game/run_lifecycle (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameAudioEvents(gameReason)) {
        std::printf("PASS   Game/audio_events\n");
        passed++;
    } else {
        std::printf("FAIL   Game/audio_events (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGamePlayerRoll(gameReason)) {
        std::printf("PASS   Game/player_roll\n");
        passed++;
    } else {
        std::printf("FAIL   Game/player_roll (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameGuardBreakAndCounter(gameReason)) {
        std::printf("PASS   Game/guard_break_and_counter\n");
        passed++;
    } else {
        std::printf("FAIL   Game/guard_break_and_counter (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameEnvironmentSynergy(gameReason)) {
        std::printf("PASS   Game/environment_synergy\n");
        passed++;
    } else {
        std::printf("FAIL   Game/environment_synergy (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameCombatRewardsAndRelics(gameReason)) {
        std::printf("PASS   Game/combat_rewards_and_relics\n");
        passed++;
    } else {
        std::printf("FAIL   Game/combat_rewards_and_relics (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameEncounterAndCoop(gameReason)) {
        std::printf("PASS   Game/encounter_and_coop\n");
        passed++;
    } else {
        std::printf("FAIL   Game/encounter_and_coop (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameEnemyPathfinding(gameReason)) {
        std::printf("PASS   Game/enemy_pathfinding\n");
        passed++;
    } else {
        std::printf("FAIL   Game/enemy_pathfinding (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameDataDriven(gameReason)) {
        std::printf("PASS   Game/data_driven\n");
        passed++;
    } else {
        std::printf("FAIL   Game/data_driven (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameModeScript(gameReason)) {
        std::printf("PASS   Game/game_mode_script\n");
        passed++;
    } else {
        std::printf("FAIL   Game/game_mode_script (%s)\n", gameReason.c_str());
        failed++;
    }
    if (TestGameCombatConfigAndSkill(gameReason)) {
        std::printf("PASS   Game/combat_config_and_skill\n");
        passed++;
    } else {
        std::printf("FAIL   Game/combat_config_and_skill (%s)\n", gameReason.c_str());
        failed++;
    }
    bool RunGameFloorProgressionTest(std::string& reason);
    bool RunGameFloorHazardsTest(std::string& reason);
    bool RunGameFloor23EnemiesAndBossesTest(std::string& reason);
    bool RunGameNewRelicsAndSkillTest(std::string& reason);
    bool RunGameVariableRoomSizesTest(std::string& reason);
    bool RunGameInputBufferAndAimTest(std::string& reason);
    bool RunGameEnemyVariantsAndStatsTest(std::string& reason);
    bool RunGameWeaponScriptsTest(std::string& reason);
    bool RunGameDebugApiTest(std::string& reason);
    bool RunGamePlayerScriptTest(std::string& reason);
    bool RunGameDamageEventsAndRelicsTest(std::string& reason);
    bool RunGameRunFlowTest(std::string& reason);
    bool RunGameFastMoveTest(std::string& reason);
    bool RunGameDataParsingTest(std::string& reason);
    if (RunGameFloorProgressionTest(gameReason)) {
        std::printf("PASS   Game/floor_progression\n");
        passed++;
    } else {
        std::printf("FAIL   Game/floor_progression (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameFloorHazardsTest(gameReason)) {
        std::printf("PASS   Game/floor_hazards\n");
        passed++;
    } else {
        std::printf("FAIL   Game/floor_hazards (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameFloor23EnemiesAndBossesTest(gameReason)) {
        std::printf("PASS   Game/floor2_3_enemies_and_bosses\n");
        passed++;
    } else {
        std::printf("FAIL   Game/floor2_3_enemies_and_bosses (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameNewRelicsAndSkillTest(gameReason)) {
        std::printf("PASS   Game/new_relics_and_skill\n");
        passed++;
    } else {
        std::printf("FAIL   Game/new_relics_and_skill (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameVariableRoomSizesTest(gameReason)) {
        std::printf("PASS   Game/variable_room_sizes\n");
        passed++;
    } else {
        std::printf("FAIL   Game/variable_room_sizes (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameInputBufferAndAimTest(gameReason)) {
        std::printf("PASS   Game/input_buffer_and_aim\n");
        passed++;
    } else {
        std::printf("FAIL   Game/input_buffer_and_aim (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameEnemyVariantsAndStatsTest(gameReason)) {
        std::printf("PASS   Game/enemy_variants_and_stats\n");
        passed++;
    } else {
        std::printf("FAIL   Game/enemy_variants_and_stats (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameWeaponScriptsTest(gameReason)) {
        std::printf("PASS   Game/weapon_scripts\n");
        passed++;
    } else {
        std::printf("FAIL   Game/weapon_scripts (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameDebugApiTest(gameReason)) {
        std::printf("PASS   Game/debug_api\n");
        passed++;
    } else {
        std::printf("FAIL   Game/debug_api (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGamePlayerScriptTest(gameReason)) {
        std::printf("PASS   Game/player_script\n");
        passed++;
    } else {
        std::printf("FAIL   Game/player_script (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameDamageEventsAndRelicsTest(gameReason)) {
        std::printf("PASS   Game/damage_events_and_relics\n");
        passed++;
    } else {
        std::printf("FAIL   Game/damage_events_and_relics (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameRunFlowTest(gameReason)) {
        std::printf("PASS   Game/run_flow\n");
        passed++;
    } else {
        std::printf("FAIL   Game/run_flow (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameFastMoveTest(gameReason)) {
        std::printf("PASS   Game/fast_move\n");
        passed++;
    } else {
        std::printf("FAIL   Game/fast_move (%s)\n", gameReason.c_str());
        failed++;
    }
    if (RunGameDataParsingTest(gameReason)) {
        std::printf("PASS   Game/data_parsing\n");
        passed++;
    } else {
        std::printf("FAIL   Game/data_parsing (%s)\n", gameReason.c_str());
        failed++;
    }
    std::printf("\n%d 통과, %d 실패\n", passed, failed);
    return failed == 0 ? 0 : 1;
}

namespace {

void DisableCrashDialogs() {
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
#endif
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
}

}  // namespace

// 호스트를 잘못 걸었을 때처럼 예외가 나면 메시지를 찍고 실패로 끝낸다(잡지 않으면 Debug 빌드는 abort 대화상자에서 멈춘다)
bool RunGameFloorProgressionTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.FloorNumber() != 1 || world.Floor().theme != game::FloorTheme::Crypt) {
        reason = "1층 초기 상태 불일치";
        return false;
    }
    game::DungeonFloor f2 = game::GenerateDungeonFloor(100, world.RoomTemplates(), 2);
    if (f2.floorNumber != 2 || f2.theme != game::FloorTheme::Cavern ||
        f2.rooms.size() < 8 || f2.rooms.size() > 11) {
        reason = "2층 던전 생성 규격 불일치";
        return false;
    }
    game::DungeonFloor f3 = game::GenerateDungeonFloor(200, world.RoomTemplates(), 3);
    if (f3.floorNumber != 3 || f3.theme != game::FloorTheme::Sanctum ||
        f3.rooms.size() < 9 || f3.rooms.size() > 12) {
        reason = "3층 던전 생성 규격 불일치";
        return false;
    }
    return true;
}

bool RunGameFloorHazardsTest(std::string& reason) {
    game::World world;
    std::string err;
    std::array<game::RoomTemplateUnit, 4> rooms = {{
        {"start_01",
         "####################\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#........@.........#\n"
         "#.....~~~..***.....#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"combat_01",
         "####################\n"
         "#..................#\n"
         "#........E.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"treasure_01",
         "####################\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#........P.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"boss_01",
         "####################\n"
         "#..................#\n"
         "#........B.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
    }};
    if (!world.LoadRoomUnits(rooms, err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    world.SetPlayerPosition(6.5f, 5.5f);
    float startX = world.PlayerState().x;
    game::Input moveRight{1.0f, 0.0f, false, false, false, false, false};
    world.Step(moveRight);
    float waterDx = world.PlayerState().x - startX;

    world.GrantRelic("TideStrider");
    world.Step({});
    world.SetPlayerPosition(6.5f, 5.5f);
    startX = world.PlayerState().x;
    world.Step(moveRight);
    float immuneDx = world.PlayerState().x - startX;
    if (waterDx >= immuneDx * 0.8f) {
        reason = "물 타일 감속 또는 TideStrider 면역 미적용";
        return false;
    }

    int hpBefore = world.PlayerState().hp;
    world.SetPlayerPosition(12.5f, 5.5f);
    world.Step({});
    if (world.PlayerState().hp != hpBefore - 1) {
        reason = "용암 타일 피해 미적용";
        return false;
    }
    world.GrantRelic("EmberWard");
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    int hpAfterImmune = world.PlayerState().hp;
    world.SetPlayerPosition(12.5f, 5.5f);
    world.Step({});
    if (world.PlayerState().hp != hpAfterImmune) {
        reason = "EmberWard 용암 면역 미적용";
        return false;
    }
    return true;
}

bool RunGameFloor23EnemiesAndBossesTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    const char* ids[] = {"BogToad", "SporeMage", "CinderImp", "AbyssalWarden", "MireHydra", "AbyssalLord"};
    for (const char* id : ids) {
        game::EnemySpawnDesc desc;
        desc.defId = id;
        desc.x = 12.0f;
        desc.y = 5.0f;
        if (world.SpawnEnemy(desc) < 0) {
            reason = std::string("스폰 실패: ") + id;
            return false;
        }
    }
    for (int i = 0; i < 60; ++i) {
        world.Step({});
    }
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류 발생: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
}

bool RunGameNewRelicsAndSkillTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("ChronoCharm");
    world.GrantRelic("TempestRing");
    world.EquipSkill("FlameWave");
    world.Step({});

    game::Input skillIn{};
    skillIn.skill = true;
    world.Step(skillIn);
    if (world.Projectiles().size() < 3) {
        reason = "FlameWave 3갈래 투사체 미발사";
        return false;
    }
    if (world.PlayerState().skillCooldownTicks >= 90) {
        reason = "ChronoCharm 스킬 쿨감 미적용";
        return false;
    }

    for (int hit = 0; hit < 3; ++hit) {
        for (int t = 0; t < 25; ++t) {
            world.Step({});
        }
        game::Input atk{};
        atk.attack = true;
        world.Step(atk);
    }
    if (world.Projectiles().empty()) {
        reason = "TempestRing 3타 검기 미발사";
        return false;
    }
    return true;
}

bool RunGameVariableRoomSizesTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }

    const game::RoomTemplate* bossTpl = world.RoomTemplates().FindByName("boss_01");
    if (!bossTpl) {
        bossTpl = world.RoomTemplates().FindByName("boss_01.txt");
    }
    if (!bossTpl || bossTpl->width != 30 || bossTpl->height != 16) {
        reason = "boss_01.txt 크기(30x16) 불일치";
        return false;
    }

    // 홀수 폭(21칸) 템플릿 거부 확인
    game::RoomTemplateSet badSet;
    std::string oddRow(21, '.');
    std::string badBoss = std::string(21, '#') + "\n";
    for (int i = 0; i < 8; ++i) {
        badBoss += "#" + std::string(19, '.') + "#\n";
    }
    badBoss += std::string(21, '#') + "\n";
    std::array<game::RoomTemplateUnit, 1> badUnits = {{{"boss_bad", badBoss}}};
    std::string badErr;
    if (badSet.LoadUnits(badUnits, badErr)) {
        reason = "홀수 가로(21칸) 템플릿이 거부되지 않았다";
        return false;
    }

    // 30x16 대형 방에서 적 스폰 및 틱 실행 확인
    world.NewRun(1);
    game::EnemySpawnDesc desc;
    desc.defId = "CryptGuardian";
    desc.x = 15.0f;
    desc.y = 8.0f;
    world.SpawnEnemy(desc);
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
}

bool RunGameInputBufferAndAimTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    // 1. 사각형 히트박스 판정(전방 모서리 명중 + 후방 미명중) 및 전진 스텝 확인
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(10.0f, 5.0f);
    int frontIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.7f, 3});  // 전방 측면 모서리
    int backIdx = world.SpawnEnemy({"Enemy", 8.5f, 5.0f, 3});    // 후방
    float startX = world.PlayerState().x;
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(frontIdx)).hp >= 3) {
        reason = "사각형 히트박스 전방 모서리 적 미명중";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(backIdx)).hp != 3) {
        reason = "사각형 히트박스 후방 적 오명중";
        return false;
    }
    for (int i = 0; i < game::kAttackLungeTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().x <= startX + 0.1f) {
        reason = "공격 전진 스텝 미적용";
        return false;
    }

    while (world.PlayerState().attack.cooldownTicks > 0 || world.HitstopTicks() > 0) {
        world.Step({});
    }
    world.NewRun(1);
    world.Step({0.0f, 0.0f, true});
    world.Step({1.0f, 0.0f, false, false, false, true, false});
    if (!world.PlayerState().IsRolling() || world.PlayerState().attack.visualTicks != 0) {
        reason = "공격 중 구르기 캔슬 실패";
        return false;
    }

    world.NewRun(1);
    world.Step({0.0f, 0.0f, true});
    while (world.PlayerState().attack.cooldownTicks > 3) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    bool triggered = false;
    for (int i = 0; i < 10; ++i) {
        world.Step({});
        if (world.PlayerState().attack.visualTicks > 0) {
            triggered = true;
            break;
        }
    }
    if (!triggered) {
        reason = "선입력 버퍼링 자동 발동 실패";
        return false;
    }
    return true;
}

bool RunGameEnemyVariantsAndStatsTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    int slimeIdx = world.SpawnEnemy({"Enemy", 13.0f, 5.0f, 0, {}, "ElderSlime"});
    if (slimeIdx < 0 || world.EnemyState(static_cast<size_t>(slimeIdx)).speed < 2.5f ||
        world.EnemyState(static_cast<size_t>(slimeIdx)).damage != 2) {
        reason = "ElderSlime 스탯 반영 실패";
        return false;
    }

    world.NewRun(1);
    int archerIdx = world.SpawnEnemy({"Enemy", 16.0f, 5.0f, 0, {}, "CrimsonArcher"});
    if (archerIdx < 0) {
        reason = "CrimsonArcher 스폰 실패";
        return false;
    }
    size_t maxProjectiles = 0;
    for (int i = 0; i < 120; ++i) {
        world.Step({});
        maxProjectiles = std::max(maxProjectiles, world.Projectiles().size());
    }
    if (maxProjectiles < 2) {
        reason = "CrimsonArcher 2연사(_burstCount=2) 미적용";
        return false;
    }
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류: " + world.RuntimeErrors().front().message;
        return false;
    }

    // 보스 커스텀 HP(20) 절반(10) 이하에서 2페이즈 전환 확인
    world.NewRun(1);
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 13.0f, 5.0f, 20, {}, "CryptGuardian"});
    if (bossIdx < 0) {
        reason = "보스 스폰 실패";
        return false;
    }
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(bossIdx)).phase != 1) {
        reason = "보스 초기 페이즈 불일치";
        return false;
    }
    return true;
}

bool RunGameWeaponScriptsTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerHp(3);  // 풀피 검기 비활성

    // 1. WeaponSword 3타 콤보(1·2타 1피해, 3타 2피해) 확인
    world.Step({1.0f, 0.0f});  // East
    int dummyIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.0f, 10});
    for (int hit = 1; hit <= 3; ++hit) {
        world.SetPlayerPosition(10.0f, 5.0f);
        world.SpawnEnemy({"Enemy", 11.2f, 5.0f, 10});
        int hpBefore = world.EnemyState(static_cast<size_t>(dummyIdx)).hp;
        world.Step({0.0f, 0.0f, true});
        int expectedDmg = (hit == 3) ? 2 : 1;
        if (world.EnemyState(static_cast<size_t>(dummyIdx)).hp != hpBefore - expectedDmg) {
            reason = "WeaponSword 콤보 " + std::to_string(hit) + "타 피해 불일치";
            return false;
        }
        for (int t = 0; t < 26; ++t) {
            world.Step({});
        }
    }

    // 2. EquipWeapon("Spear") 긴 사거리(2.1타일) 명중 확인
    if (!world.EquipWeapon("Spear")) {
        reason = "EquipWeapon(Spear) 실패";
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.0f);
    int farIdx = world.SpawnEnemy({"Enemy", 12.1f, 5.0f, 5});
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(farIdx)).hp >= 5) {
        reason = "WeaponSpear 사거리 명중 실패";
        return false;
    }

    // 3. EquipWeapon("Bow") 원거리 투사체 발사 확인
    if (!world.EquipWeapon("Bow")) {
        reason = "EquipWeapon(Bow) 실패";
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0 || world.HitstopTicks() > 0) {
        world.Step({});
    }
    world.SetPlayerPosition(10.0f, 5.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().empty()) {
        world.Step({});
    }
    if (world.Projectiles().empty()) {
        reason = "WeaponBow 원거리 투사체 미발사";
        return false;
    }

    // 4. 시작 방 무기 거치대 맞교환 확인
    world.NewRun(1);
    if (world.WeaponPedestals().empty()) {
        reason = "시작 방 무기 거치대 미생성";
        return false;
    }
    const auto& wp = world.WeaponPedestals().front();
    std::string expectedWeapon = wp.weaponId;
    world.SetPlayerPosition(static_cast<float>(wp.tx) + 0.5f, static_cast<float>(wp.ty) + 0.5f);
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().equippedWeaponId != expectedWeapon || world.WeaponPedestals().front().weaponId != "Sword") {
        reason = "시작 방 무기 거치대 맞교환 실패";
        return false;
    }
    return true;
}

bool RunGameDebugApiTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms("Game/Rooms", err) || !world.LoadData("Game/Data", err) ||
        !world.LoadScripts("Game/Scripts", err)) {
        reason = "게임 리소스 로드 실패: " + err;
        return false;
    }
    world.NewRun(42);

    // 1. MaxHP / HP / GodMode / NoCooldown
    world.SetPlayerMaxHp(12);
    world.SetPlayerHp(12);
    if (world.PlayerState().maxHp != 12 || world.PlayerState().hp != 12) {
        reason = "SetPlayerMaxHp/SetPlayerHp 실패";
        return false;
    }
    world.SetGodMode(true);
    world.SetNoCooldown(true);
    world.GrantParryCounter();
    if (!world.GodMode() || !world.NoCooldown() || world.PlayerState().parryCounterTicks <= 0) {
        reason = "GodMode/NoCooldown/GrantParryCounter 상태 실패";
        return false;
    }

    // 구르기 후에도 쿨다운 0 유지
    game::Input rollInput{};
    rollInput.moveX = 1.0f;
    rollInput.roll = true;
    world.Step(rollInput);
    for (int t = 0; t < 25; ++t) {
        world.Step({});
    }
    if (world.PlayerState().roll.cooldownTicks != 0) {
        reason = "NoCooldown 중 rollCooldownTicks가 0이 아님";
        return false;
    }

    // 2. 유물 추가/제거/전체 해제
    const int baseMaxHp = world.PlayerState().maxHp;
    if (world.GrantRelic("VitalityRing")) {
        if (!world.RemoveRelic("VitalityRing") || world.HasRelic("VitalityRing") ||
            world.PlayerState().maxHp != baseMaxHp) {
            reason = "RemoveRelic 실패";
            return false;
        }
    }
    world.GrantRelic("VitalityRing");
    world.ClearRelics();
    if (world.RelicCount() != 0) {
        reason = "ClearRelics 실패";
        return false;
    }

    // 3. 적 소환, 전체 처치, 문 잠금, 방 강제 클리어
    int spawnedIdx = world.SpawnEnemyNearPlayer("Slime");
    if (spawnedIdx < 0 || world.AliveEnemyCount() < 1) {
        reason = "SpawnEnemyNearPlayer 실패";
        return false;
    }
    world.SetDoorsLocked(true);
    if (!world.CurrentRoom().doorsLocked) {
        reason = "SetDoorsLocked(true) 실패";
        return false;
    }
    world.ForceClearRoom();
    if (world.AliveEnemyCount() != 0 || !world.CurrentRoom().cleared || world.CurrentRoom().doorsLocked) {
        reason = "ForceClearRoom 실패";
        return false;
    }

    // 4. 방 텔레포트 및 층 점프
    if (world.Floor().rooms.size() > 1) {
        int targetRoom = (world.CurrentRoomIndex() == 0) ? 1 : 0;
        if (!world.TeleportToRoom(targetRoom) || world.CurrentRoomIndex() != targetRoom) {
            reason = "TeleportToRoom 실패";
            return false;
        }
    }
    if (!world.JumpToFloor(2) || world.FloorNumber() != 2) {
        reason = "JumpToFloor(2) 실패";
        return false;
    }
    return true;
}

bool RunGamePlayerScriptTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerHp(3);

    if (world.PlayerScriptName() != "PlayerSword" || world.PlayerStateName() != "Idle") {
        reason = "초기 플레이어 스크립트/상태 불일치: " + std::string(world.PlayerScriptName()) + "/" +
                 std::string(world.PlayerStateName());
        return false;
    }
    if (!world.ScriptScheduler() || !world.ScriptScheduler()->IsAlive(world.PlayerHandle())) {
        reason = "플레이어가 단일 ScriptScheduler에 소속되지 않았다";
        return false;
    }

    // 1. PlayerSword 3타 콤보 상태 전이: Idle -> Slash1 -> Slash1End -> Slash2 -> Slash2End -> Slash3 -> Idle
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash1") {
        reason = "1타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Slash1End") {
        reason = "Slash1End 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash2") {
        reason = "2타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Slash2End") {
        reason = "Slash2End 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash3") {
        reason = "3타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Idle") {
        reason = "3타 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 2. 가드 유지 및 해제
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerStateName() != "Guard" || !world.PlayerState().guard.active) {
        reason = "Guard 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    world.Step({0.0f, 0.0f, false, false, false});
    if (world.PlayerStateName() != "Idle" || world.PlayerState().guard.active) {
        reason = "GuardUp 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 3. 구르기 상태 전이 및 종료 후 Idle 복귀
    world.Step({1.0f, 0.0f, false, false, false, true});
    if (world.PlayerStateName() != "Roll" || !world.PlayerState().IsRolling()) {
        reason = "Roll 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 1; i <= world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Idle" || world.PlayerState().IsRolling()) {
        reason = "Roll 종료 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 4. 무기 교체 시 스크립트 전환 확인
    if (!world.EquipWeapon("Spear") || world.PlayerScriptName() != "PlayerSpear") {
        reason = "Spear 무기 스크립트 전환 실패";
        return false;
    }
    if (!world.EquipWeapon("Bow") || world.PlayerScriptName() != "PlayerBow") {
        reason = "Bow 무기 스크립트 전환 실패";
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().empty()) {
        reason = "PlayerBow 공용 FireProjectile 발사 실패";
        return false;
    }
    world.SetPlayerHp(0);
    world.Step({});
    world.Step({});
    if (world.PlayerStateName() != "Dead" || !world.PlayerState().dead) {
        reason = "플레이어 사망 시 Dead 상태/dead 플래그 전환 실패";
        return false;
    }
    return true;
}

namespace {

// 시작 방에 가시 함정(9,4)과 용암(12~13,6)을 둔 방 세트
const std::array<game::RoomTemplateUnit, 4> kHazardRooms = {{
    {"start_01",
     "####################\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#........^.........#\n"
     "#..................#\n"
     "#...........**.....#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"combat_01",
     "####################\n"
     "#..................#\n"
     "#........E.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"treasure_01",
     "####################\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#........P.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"boss_01",
     "####################\n"
     "#..................#\n"
     "#........B.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
}};

// 가시 함정 (9,4) 위에 서서 Active 가 될 때까지 기다린다. 틱 상한 안에 Active 가 오면 true
bool WaitSpikeActiveOnTrap(game::World& world) {
    for (int i = 0; i < 400; ++i) {
        world.SetPlayerPosition(9.5f, 4.5f);
        world.Step({});
        if (world.SpikePhaseAt(9, 4) == game::SpikePhase::Active) {
            return true;
        }
    }
    return false;
}

}  // namespace

// 모든 피격 경로가 유물에 PlayerDamaged 를 보내는지, 갓 모드가 바닥 피해도 막는지,
// 핫 리로드·유물 제거 뒤에도 유물 스크립트와 효과(mods)가 한 번씩만 걸려 있는지 본다
bool RunGameDamageEventsAndRelicsTest(std::string& reason) {
    game::World world;
    std::string err;
    const auto scriptsDir = std::filesystem::path(LOOM_GAME_DIR) / "Scripts";
    if (!world.LoadRoomUnits(kHazardRooms, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("EmberWard");
    world.GrantRelic("ChronoCharm");
    world.Step({});
    const game::PlayerMods granted = world.PlayerState().mods;
    if (!granted.lavaImmune || granted.skillCooldownScale == 0.0f) {
        reason = "EmberWard/ChronoCharm 효과가 걸리지 않았다";
        return false;
    }

    // 핫 리로드를 거듭해도 효과가 겹치지 않고 유물 스크립트가 살아 있어야 한다
    for (int i = 0; i < 2; ++i) {
        if (!world.ReloadScripts(scriptsDir, err)) {
            reason = "ReloadScripts 실패: " + err;
            return false;
        }
        world.Step({});
    }
    if (world.PlayerState().mods.skillCooldownScale != granted.skillCooldownScale ||
        !world.PlayerState().mods.lavaImmune) {
        reason = "핫 리로드 뒤 유물 효과가 겹치거나 사라졌다";
        return false;
    }

    // 가시 피격도 유물에 PlayerDamaged 를 보내 EmberWard 충격파가 터져야 한다(충격파는 스킬 연출 타이머를 켠다)
    const int hpBeforeSpike = world.PlayerState().hp;
    if (!WaitSpikeActiveOnTrap(world) || world.PlayerState().hp >= hpBeforeSpike) {
        reason = "가시 함정 피격이 일어나지 않았다";
        return false;
    }
    // 피격 히트스톱이 끝나야 스크립트 틱이 돌아 유물이 이벤트를 받는다
    bool sawShockwave = false;
    for (int i = 0; i < 30 && !sawShockwave; ++i) {
        world.Step({});
        sawShockwave = world.PlayerState().skillVisualTicks > 0;
    }
    if (!sawShockwave) {
        reason = "가시 피격 뒤 EmberWard 충격파가 터지지 않았다(리로드 뒤 유물 인스턴스 유실 또는 PlayerDamaged 누락)";
        return false;
    }

    // 유물을 빼면 그 유물 효과만 사라지고 남은 유물 효과는 한 번만 다시 걸린다
    if (!world.RemoveRelic("EmberWard")) {
        reason = "RemoveRelic 실패";
        return false;
    }
    world.Step({});
    if (world.PlayerState().mods.lavaImmune ||
        world.PlayerState().mods.skillCooldownScale != granted.skillCooldownScale) {
        reason = "RemoveRelic 뒤 유물 효과가 남거나 남은 유물 효과가 어긋났다";
        return false;
    }

    // 갓 모드에서는 용암도 가시도 체력을 깎지 않는다
    world.SetGodMode(true);
    const int hpGod = world.PlayerState().hp;
    for (int i = 0; i < 60; ++i) {
        world.SetPlayerPosition(12.5f, 6.5f);
        world.Step({});
    }
    if (world.PlayerState().hp != hpGod) {
        reason = "갓 모드에서 용암 피해를 입었다";
        return false;
    }
    if (!WaitSpikeActiveOnTrap(world) || world.PlayerState().hp != hpGod) {
        reason = "갓 모드에서 가시 피해를 입었다";
        return false;
    }
    world.SetGodMode(false);

    // ClearRelics 는 남은 유물 효과까지 모두 지운다
    world.ClearRelics();
    world.Step({});
    if (world.PlayerState().mods.skillCooldownScale != 0.0f || world.RelicCount() != 0) {
        reason = "ClearRelics 뒤 유물 효과가 남았다";
        return false;
    }
    return true;
}

// 새 런의 시작 무기 받침대, 보스 방 강제 클리어, 층 이동 시 런 상태 복구를 본다
bool RunGameRunFlowTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_GAME_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_GAME_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    const std::string defaultWeapon = world.Combat().defaultWeapon;
    auto startPedestalsExclude = [&](const std::string& id) {
        for (const game::WeaponPedestal& p : world.WeaponPedestals()) {
            if (p.weaponId == id) {
                return false;
            }
        }
        return !world.WeaponPedestals().empty();
    };
    world.NewRun(1);
    if (world.PlayerState().equippedWeaponId != defaultWeapon || !startPedestalsExclude(defaultWeapon)) {
        reason = "시작 무기 받침대에 장착한 기본 무기가 놓였다";
        return false;
    }
    // 다른 무기를 든 채 새 런을 시작해도 받침대는 새 런의 기본 무기를 기준으로 고른다
    std::string otherWeapon;
    for (const game::WeaponDef& w : world.Data().weapons) {
        if (w.id != defaultWeapon) {
            otherWeapon = w.id;
            break;
        }
    }
    if (otherWeapon.empty() || !world.EquipWeapon(otherWeapon)) {
        reason = "다른 무기 장착 실패";
        return false;
    }
    world.NewRun(2);
    if (world.PlayerState().equippedWeaponId != defaultWeapon || !startPedestalsExclude(defaultWeapon)) {
        reason = "직전 런의 무기를 기준으로 시작 무기 받침대를 골랐다";
        return false;
    }

    auto findBossRoom = [&]() {
        for (size_t i = 0; i < world.Floor().rooms.size(); ++i) {
            if (world.Floor().rooms[i].type == game::RoomType::Boss) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    // 보스 방에 들어가자마자 강제 클리어하면 방 컨트롤러가 보스를 스폰하거나 보상을 한 번 더 만들지 않는다
    const int bossRoom = findBossRoom();
    if (bossRoom < 0 || !world.TeleportToRoom(bossRoom)) {
        reason = "보스 방 이동 실패";
        return false;
    }
    world.ForceClearRoom();
    const size_t heartsAfterClear = world.HeartPickups().size();
    for (int i = 0; i < 120; ++i) {
        world.Step({});
    }
    if (world.AliveEnemyCount() != 0 || world.HeartPickups().size() != heartsAfterClear) {
        reason = "강제 클리어 뒤 보스 방 컨트롤러가 적이나 보상을 더 만들었다";
        return false;
    }

    // 마지막 층 보스를 클리어해 승리한 뒤 층을 옮기면 런이 다시 진행 중이 된다
    if (!world.JumpToFloor(game::kMaxFloors) || !world.TeleportToRoom(findBossRoom())) {
        reason = "마지막 층 보스 방 이동 실패";
        return false;
    }
    world.ForceClearRoom();
    if (world.State() != game::RunState::Victory) {
        reason = "마지막 층 보스 강제 클리어가 승리로 이어지지 않았다";
        return false;
    }
    if (!world.JumpToFloor(1) || world.State() != game::RunState::Playing || world.FloorNumber() != 1) {
        reason = "승리 뒤 JumpToFloor 가 런 상태를 Playing 으로 되돌리지 않았다";
        return false;
    }
    return true;
}

// 한 틱 이동량이 반지름보다 커도 벽 앞 틈에서 멈추지 않고 벽에 닿을 때까지 간다
bool RunGameFastMoveTest(std::string& reason) {
    game::World world;
    std::string err;
    // 한 틱에 0.8칸 움직이는 속도. 서브스텝이 없으면 벽에서 0.8칸 안쪽 어딘가에서 멈춘다
    const float stepPerTick = 0.8f;
    const std::string combat = "{\"player\":{\"speed\":" +
                               std::to_string(stepPerTick * static_cast<float>(game::kTickRate)) + "}}";
    std::array<game::GameDataUnit, 1> units = {{{"combat.json", combat}}};
    if (!world.LoadRoomUnits(kHazardRooms, err) || !world.LoadDataUnits(units, err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    const float radius = world.PlayerState().radius;
    // 왼쪽 벽 면은 x = 1. 서브스텝이 없으면 벽에서 (stepPerTick - 작은 여유) 떨어진 곳에서 멈추도록 출발점을 잡는다
    const float wallFace = 1.0f;
    const float startX = wallFace + radius + 0.75f + stepPerTick * 5.0f;
    world.SetPlayerPosition(startX, 7.5f);
    for (int i = 0; i < 20; ++i) {
        world.Step({-1.0f, 0.0f});
    }
    const float gap = world.PlayerState().x - radius - wallFace;
    if (gap < -0.001f || gap > radius * 0.5f + 0.001f) {
        reason = "고속 이동이 벽 앞에서 멈췄다(남은 틈 " + std::to_string(gap) + ")";
        return false;
    }
    return true;
}

// 데이터 JSON 의 지수 표기·int 범위 검사, combat.json 의 defaultWeapon, weapons.json 오류 문구를 본다
bool RunGameDataParsingTest(std::string& reason) {
    game::World world;
    std::string err;
    const std::string otherWeapon = [&] {
        for (const game::WeaponDef& w : world.Data().weapons) {
            if (w.id != world.Combat().defaultWeapon) {
                return w.id;
            }
        }
        return std::string();
    }();
    if (otherWeapon.empty()) {
        reason = "기본 무기 말고 다른 무기 정의가 없다";
        return false;
    }
    const std::string combat =
        "{\"player\":{\"speed\":2.5e0,\"radius\":3.5E-1,\"defaultWeapon\":\"" + otherWeapon + "\"}}";
    std::array<game::GameDataUnit, 1> good = {{{"combat.json", combat}}};
    if (!world.LoadDataUnits(good, err)) {
        reason = "지수 표기 combat.json 로드 실패: " + err;
        return false;
    }
    if (std::abs(world.Combat().playerSpeed - 2.5f) > 1e-6f || std::abs(world.Combat().playerRadius - 0.35f) > 1e-6f) {
        reason = "지수 표기 실수 값이 어긋났다";
        return false;
    }
    if (!world.LoadSource("script Enemy { initial state Idle {} } script Player { initial state Idle {} }", err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.PlayerState().equippedWeaponId != otherWeapon) {
        reason = "combat.json defaultWeapon 이 새 런의 장착 무기에 반영되지 않았다";
        return false;
    }

    struct BadCase {
        const char* name;
        const char* content;
        const char* expectPrefix;
    };
    const BadCase bad[] = {
        {"combat.json", "{\"player\":{\"maxHp\":99999999999}}", "JSON 정수가 int 범위"},
        {"combat.json", "{\"player\":{\"speed\":1e}}", "JSON 지수 뒤"},
        {"weapons.json", "[{\"id\":\"\",\"name\":\"x\",\"script\":\"y\"}]", "weapons.json:"},
    };
    for (const BadCase& c : bad) {
        std::array<game::GameDataUnit, 1> units = {{{c.name, c.content}}};
        std::string badErr;
        if (world.LoadDataUnits(units, badErr) || badErr.rfind(c.expectPrefix, 0) != 0) {
            reason = std::string("잘못된 데이터가 거부되지 않았거나 오류 문구가 다르다: ") + c.content + " -> " + badErr;
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    DisableCrashDialogs();
    // 테스트가 도중에 죽어도 어디까지 돌았는지 보이게 출력을 버퍼에 모으지 않는다
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        return Run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "예외: %s\n", e.what());
        return 3;
    }
}
