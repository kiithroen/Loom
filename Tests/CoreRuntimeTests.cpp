// 스케줄러·핸들·despawn·필드 접근·대기 바인딩·바이트코드 헤더·프레임워크 런타임·호스트 매니페스트·추적·개발 도구 테스트 묶음이다.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <source_location>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "Framework/DebugTime.h"
#include "Loom/Embed/FixedLoop.h"
#include "Framework/Input.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Compiler.h"
#include "Loom/CompilerInternal.h"
#include "Loom/Debug.h"
#include "Loom/Host.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/RuntimeTools.h"
#include "Loom/Disassembler.h"
#include "Loom/Scheduler.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "TestSupport.h"

namespace {

static bool TestCoreHostManifest(std::string& reason) {
    loom::Host src;
    loom::AddStandardLibrary(src);
    src.Enum("TileKind", {{"Floor", 0}, {"Wall", 1}, {"Spike", 2}});
    src.Bind("AddNums(a, b)", [](int64_t a, int64_t b) { return a + b; });
    src.BindWait("WaitCustom( ticks )", [](int64_t ticks) -> loom::WaitResult<int64_t> {
        if (ticks <= 0) return loom::WaitResult<int64_t>::Done(0);
        return loom::WaitResult<int64_t>::Done(ticks);
    });
    src.Property("TickCount", []() -> int64_t { return 42; });
    src.ObjectProperty("Hp", [](loom::ObjectHandle) -> int64_t { return 10; });
    src.ObjectBind("Hurt(amount)", [](loom::ObjectHandle, int64_t) {});

    // 등록 이름의 인자 이름은 나눠 담고, 수가 인자 수와 다르거나 이름이 아니면 거부한다
    const loom::HostFunction* addNums = src.Find("AddNums");
    const loom::HostFunction* hurt = src.FindObjectMember("Hurt");
    if (!addNums || addNums->paramNames != std::vector<std::string>{"a", "b"} || !src.Find("WaitCustom") ||
        src.Find("WaitCustom")->paramNames != std::vector<std::string>{"ticks"} || !hurt ||
        hurt->paramNames != std::vector<std::string>{"amount"}) {
        reason = "등록 이름의 인자 이름을 나누지 못했다";
        return false;
    }
    std::string err;
    const std::pair<const char*, const char*> badNames[] = {
        {"Short(a)", "인자 이름 수(1)가 인자 수(2)와 다르다"},
        {"Long(a, b, c)", "인자 이름 수(3)가 인자 수(2)와 다르다"},
        {"Digit(a, 1b)", "인자 이름이 올바르지 않다"},
        {"Open(a, b", "인자 이름은 이름(a, b) 꼴로 적는다"},
    };
    for (const auto& [name, expected] : badNames) {
        err.clear();
        if (src.Bind(name, [](int64_t, int64_t) {}, &err) >= 0 || err.find(expected) == std::string::npos) {
            reason = std::string("잘못된 인자 이름 등록의 오류가 다르다: '") + err + "' (기대: " + expected + ")";
            return false;
        }
    }

    std::string json = src.ExportManifestJson();
    loom::Host dst;
    if (!dst.ImportManifestJson(json, &err)) {
        reason = "ImportManifestJson 실패: " + err;
        return false;
    }
    if (!dst.Find("AddNums") || dst.Find("AddNums")->paramNames != std::vector<std::string>{"a", "b"} ||
        !dst.FindObjectMember("Hurt") || dst.FindObjectMember("Hurt")->paramNames != std::vector<std::string>{"amount"}) {
        reason = "매니페스트가 인자 이름을 옮기지 못했다";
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

    // tickRate: 내보낸 값이 그대로 돌아오고, 필드가 없으면 기본값, 1 미만이면 거부한다
    constexpr int kRate = 30;  // 기본값과 다른 아무 값
    int tickRate = 0;
    if (!loom::Host().ImportManifestJson(src.ExportManifestJson(kRate), &err, &tickRate) || tickRate != kRate) {
        reason = "매니페스트가 tickRate 를 옮기지 못했다: " + std::to_string(tickRate);
        return false;
    }
    if (!loom::Host().ImportManifestJson(R"({"version": 1})", &err, &tickRate) || tickRate != loom::kDefaultTickRate) {
        reason = "tickRate 가 없는 매니페스트는 기본 틱 레이트여야 한다: " + std::to_string(tickRate);
        return false;
    }
    // source: 등록 함수는 부른 파일을 남기고, 매니페스트에는 sourceBase 기준 상대 경로로 적으며, 읽을 때 그대로 둔다.
    // 매니페스트에 source 가 없는 항목은 읽는 쪽(Host.cpp)으로 채우지 않는다
    const std::string here = std::source_location::current().file_name();
    if (src.Find("AddNums")->source != here || src.FindEnum("TileKind")->source != here) {
        reason = "등록 함수가 부른 파일을 남기지 않았다: " + src.Find("AddNums")->source;
        return false;
    }
    {
        const std::u8string base = std::filesystem::path(here).parent_path().generic_u8string();
        loom::Host back;
        if (!back.ImportManifestJson(src.ExportManifestJson(loom::kDefaultTickRate,
                                                            std::string(base.begin(), base.end())),
                                     &err) ||
            back.Find("AddNums")->source != "CoreRuntimeTests.cpp" ||
            back.FindEnum("TileKind")->source != "CoreRuntimeTests.cpp") {
            reason = "매니페스트가 등록 파일을 상대 경로로 옮기지 못했다: " + err;
            return false;
        }
        loom::Host bare;
        if (!bare.ImportManifestJson(R"({"version": 1, "enums": [{"name": "E", "members": {"A": 0}}], "functions": [{"name": "F"}]})",
                                     &err) ||
            !bare.Find("F")->source.empty() || !bare.FindEnum("E")->source.empty()) {
            reason = "source 없는 매니페스트 항목에 등록 파일을 채웠다";
            return false;
        }
    }
    if (loom::Host().ImportManifestJson(R"({"version": 1, "tickRate": 0})", &err, &tickRate) ||
        err.find("tickRate") == std::string::npos) {
        reason = "1 미만의 tickRate 를 거부하지 않았다: " + err;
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
    // 잘못된 항목은 자리를 붙여 거부한다
    const std::pair<const char*, const char*> badEntries[] = {
        {R"({"version": 1, "enums": [{"name": "E", "members": {"A": 1.5}}]})", "enums[0].members.A: 정수가 아니다"},
        {R"({"version": 1, "functions": [{"name": "F", "params": ["int", "nope"]}]})", "functions[0].params[1]: 알 수 없는 호스트 타입"},
        {R"({"version": 1, "functions": [{"name": "F", "waits": 1}]})", "functions[0]: waits 가 불리언이 아니다"},
        {R"({"version": "1"})", "version 가 정수가 아니다"},
        {R"({"version": 1, "functions": [{"name": "G", "params": ["int"], "paramNames": ["a", "b"]}]})",
         "인자 이름 수(2)가 인자 수(1)와 다르다"},
        {R"({"version": 1, "functions": [{"name": "G", "params": ["int"], "paramNames": [3]}]})",
         "functions[0].paramNames[0]: 문자열이 아니다"},
    };
    for (const auto& [badJson, expected] : badEntries) {
        err.clear();
        if (dst.ImportManifestJson(badJson, &err) || err.find(expected) == std::string::npos) {
            reason = std::string("잘못된 매니페스트 오류가 다르다: '") + err + "' (기대: " + expected + ")";
            return false;
        }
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
    return true;
}

// 매니페스트가 호스트 함수의 enum 타입(paramEnums·returnEnum)을 싣고, 매니페스트만으로 복원한 호스트가 등록한 호스트와 같은
// 컴파일 검사를 한다. enum 타입 필드가 없는 매니페스트는 전과 같이 정수 자리로 읽힌다
static bool TestHostManifestEnumTypes(std::string& reason) {
    using Names = std::vector<std::string>;
    loom::Host src;
    src.Enum("Side", {{"Left", 0}, {"Right", 1}});
    src.Enum("Shot", {{"Soft", 0}, {"Hard", 1}});
    src.Bind("SetGuard(active, Side side)", [](bool, int64_t) {});
    src.Bind("Side Opposite(Side side)", [](int64_t side) -> int64_t { return 1 - side; });
    src.Property("Side Facing", []() -> int64_t { return 1; });
    src.ObjectBind("Side Turn(Side to, steps)", [](loom::ObjectHandle, int64_t to, int64_t) -> int64_t { return to; });
    src.Bind("SetRaw(side)", [](int64_t) {});

    auto count = [](const std::string& text, std::string_view needle) {
        int n = 0;
        for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) {
            n++;
        }
        return n;
    };
    const std::string json = src.ExportManifestJson();
    // 적은 함수에만 필드가 붙는다: 인자 SetGuard·Opposite·Turn, 반환 Opposite·Facing·Turn
    if (json.find(R"("paramEnums": ["", "Side"])") == std::string::npos ||
        json.find(R"("paramEnums": ["", "Side", ""])") == std::string::npos ||
        json.find(R"("returnEnum": "Side")") == std::string::npos || count(json, "\"paramEnums\"") != 3 ||
        count(json, "\"returnEnum\"") != 3) {
        reason = "매니페스트에 enum 타입이 적은 함수에만 실려야 한다:\n" + json;
        return false;
    }

    std::string err;
    loom::Host dst;
    if (!dst.ImportManifestJson(json, &err)) {
        reason = "enum 타입이 실린 매니페스트를 읽지 못했다: " + err;
        return false;
    }
    if (dst.Find("SetGuard")->paramEnums != Names{"", "Side"} || dst.Find("Opposite")->returnEnum != "Side" ||
        dst.Find("Facing")->returnEnum != "Side" || dst.FindObjectMember("Turn")->paramEnums != Names{"", "Side", ""} ||
        !dst.Find("SetRaw")->paramEnums.empty() || dst.ExportManifestJson() != json) {
        reason = "매니페스트가 enum 타입을 그대로 옮기지 못했다";
        return false;
    }
    if (!dst.ImportManifestJson(json, &err)) {
        reason = "같은 매니페스트를 다시 읽지 못했다: " + err;
        return false;
    }

    // 등록한 호스트와 매니페스트만으로 복원한 호스트의 진단이 같다
    auto firstError = [](const std::string& source, const loom::Host& host) {
        loom::StringPool strings;
        const loom::CompileResult res = loom::CompileSource(source, strings, host);
        return res.module ? std::string() : res.diagnostics.empty() ? std::string("(진단 없음)") : res.diagnostics[0].message;
    };
    const std::string inScript = "script P { initial state S { enter { ";
    const std::pair<std::string, const char*> cases[] = {
        {"SetGuard(true, Side.Right); Side s = Opposite(Facing); int n = Opposite(s); SetRaw(1); SetRaw(Shot.Hard);", ""},
        {inScript + "Side t = self.Turn(Side.Left, 2); } } }", ""},
        {"SetGuard(true, 1);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
        {"SetGuard(true, Shot.Hard);", "인자 타입이 맞지 않는다(기대: Side, 받은 값: Shot)"},
        {"bool b = Opposite(Side.Left) == Shot.Soft;", "비교할 수 없다: Side == Shot"},
        {"Shot s = Facing;", "Shot 변수에 넣을 수 없는 값이다: Side"},
        {inScript + "self.Turn(1, 2); } } }", "인자 타입이 맞지 않는다(기대: Side, 받은 값: int)"},
    };
    for (const auto& [source, expected] : cases) {
        const std::string fromHost = firstError(source, src);
        const std::string fromManifest = firstError(source, dst);
        if (fromHost != expected || fromManifest != expected) {
            reason = "매니페스트로 복원한 호스트의 enum 타입 검사가 다르다: " + source + " → 호스트 '" + fromHost +
                     "', 매니페스트 '" + fromManifest + "' (기대: '" + expected + "')";
            return false;
        }
    }

    // enum 타입 필드가 없는 매니페스트: 같은 함수가 정수와 다른 enum 을 받고 반환은 int 다
    const std::string oldJson = R"({"version": 1,
        "enums": [{"name": "Side", "members": {"Left": 0, "Right": 1}}, {"name": "Shot", "members": {"Soft": 0, "Hard": 1}}],
        "functions": [
            {"name": "SetGuard", "params": ["bool", "int"], "paramNames": ["active", "side"], "variadic": false, "returns": null,
             "waits": false, "property": false, "objectMember": false, "formatParam": -1},
            {"name": "Opposite", "params": ["int"], "paramNames": ["side"], "variadic": false, "returns": "int",
             "waits": false, "property": false, "objectMember": false, "formatParam": -1}]})";
    loom::Host old;
    if (!old.ImportManifestJson(oldJson, &err)) {
        reason = "enum 타입 필드가 없는 매니페스트를 읽지 못했다: " + err;
        return false;
    }
    if (!old.Find("SetGuard")->paramEnums.empty() || !old.Find("Opposite")->returnEnum.empty()) {
        reason = "enum 타입 필드가 없는 매니페스트의 함수에 enum 타입이 생겼다";
        return false;
    }
    if (const std::string msg = firstError(
            "SetGuard(true, 1); SetGuard(true, Shot.Hard); SetGuard(true, Side.Left); int n = Opposite(1); "
            "bool b = Opposite(Shot.Soft) == Shot.Soft;",
            old);
        !msg.empty()) {
        reason = "enum 타입 필드가 없는 매니페스트의 함수는 정수와 모든 enum 을 받아야 한다: " + msg;
        return false;
    }

    // 잘못된 enum 타입 항목은 거부한다
    const std::string enums = R"("enums": [{"name": "Side", "members": {"Left": 0}}], )";
    const std::pair<std::string, const char*> badEntries[] = {
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "params": ["int"], "paramEnums": ["Nope"]}]})",
         "등록된 호스트 enum 이 아니다('Nope'): F"},
        {R"({"version": 1, "functions": [{"name": "F", "params": ["int"], "paramEnums": ["Side"]}]})",
         "등록된 호스트 enum 이 아니다('Side'): F"},
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "params": ["float"], "paramEnums": ["Side"]}]})",
         "enum 타입(Side)을 적은 인자는 Int 여야 한다(받은 타입: float): F"},
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "params": ["int"], "paramEnums": ["", "Side"]}]})",
         "enum 타입 수(2)가 인자 수(1)보다 많다: F"},
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "returns": "bool", "returnEnum": "Side"}]})",
         "enum 타입(Side)을 적은 반환은 Int 여야 한다(받은 타입: bool): F"},
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "params": ["int"], "paramEnums": [3]}]})",
         "functions[0].paramEnums[0]: 문자열이 아니다"},
        {R"({"version": 1, )" + enums + R"("functions": [{"name": "F", "returns": "int", "returnEnum": 3}]})",
         "functions[0]: returnEnum 가 문자열이 아니다"},
    };
    for (const auto& [badJson, expected] : badEntries) {
        loom::Host fresh;
        err.clear();
        if (fresh.ImportManifestJson(badJson, &err) || err.find(expected) == std::string::npos) {
            reason = std::string("잘못된 enum 타입 매니페스트의 오류가 다르다: '") + err + "' (기대: " + expected + ")";
            return false;
        }
        if (fresh.Size() != 0 || !fresh.Enums().empty()) {
            reason = "거부한 매니페스트가 호스트를 바꿨다";
            return false;
        }
    }

    // 있는 함수와 enum 타입이 다르면 시그니처가 다른 것이다(적은 쪽·적지 않은 쪽 어느 방향이든)
    err.clear();
    if (dst.ImportManifestJson(oldJson, &err) || err.find("기존 호스트 함수와 시그니처가 다르다: SetGuard") == std::string::npos) {
        reason = "enum 타입을 적은 함수에 적지 않은 매니페스트를 합쳤다: " + err;
        return false;
    }
    err.clear();
    if (old.ImportManifestJson(json, &err) || err.find("기존 호스트 함수와 시그니처가 다르다: SetGuard") == std::string::npos) {
        reason = "enum 타입을 적지 않은 함수에 적은 매니페스트를 합쳤다: " + err;
        return false;
    }
    return true;
}

// 인스펙터 스냅샷의 함수 이름은 private 내부 이름이 아니라 소스에 쓴 이름이다
static bool TestInspectorPrivateName(std::string& reason) {
    const char* src = R"(
private void Nap() {
    wait 3;
}
script Sleeper {
    initial state Idle {
        enter {
            Nap();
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
    const int inst = sched.SpawnScript("Sleeper");
    sched.Tick();
    const std::vector<loom::TrackSnapshot> snaps = sched.InspectTracks(inst);
    if (snaps.size() != 1 || snaps[0].function != "Nap") {
        reason = "wait 중인 private 함수의 스냅샷 이름이 Nap 이 아니다: " +
                 (snaps.empty() ? std::string("(트랙 없음)") : snaps[0].function);
        return false;
    }
    return true;
}

// 맨 바깥 private 스크립트의 인스턴스는 상태 전환 트레이스·런타임 오류 위치·필드 오류에 소스에 쓴 이름으로 보인다
static bool TestPrivateScriptDisplayName(std::string& reason) {
    const char* src = R"(
private const int[] TABLE = { 1 };
private script Helper {
    public int hp = 1;
    initial state Idle {
        enter {
            go Boom;
        }
    }
    state Boom {
        enter {
            int i = 3;
            int x = TABLE[i];
        }
    }
}
)";
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    loom::CompileResult cr = loom::CompileSource(src, strings, host);
    if (!cr.module || cr.module->scripts.size() != 1) {
        reason = "컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*cr.module, host, strings);
    std::vector<std::string> transitions;
    loom::TraceHooks hooks;
    hooks.onTransition = [&](int64_t, int, std::string_view script, std::string_view, std::string_view) {
        transitions.emplace_back(script);
    };
    sched.SetTraceHooks(std::move(hooks));
    const loom::FieldInit unknown{"nope", loom::Value::Int(1)};
    const loom::SpawnResult bad = sched.SpawnScript(0, std::span<const loom::FieldInit>(&unknown, 1));
    if (bad.Ok() || bad.error != "Helper 스크립트에 없는 필드다: nope") {
        reason = "없는 필드 오류가 표시 이름을 보이지 않는다: " + bad.error;
        return false;
    }
    const loom::FieldInit twice[] = {{"hp", loom::Value::Int(2)}, {"hp", loom::Value::Int(3)}};
    const loom::SpawnResult dup = sched.SpawnScript(0, twice);
    if (dup.Ok() || dup.error != "Helper 스크립트의 필드를 중복 지정했다: hp") {
        reason = "필드 중복 지정 오류가 표시 이름을 보이지 않는다: " + dup.error;
        return false;
    }
    const int inst = sched.SpawnScript(0);
    std::string setError;
    if (sched.SetField(inst, "nope", loom::Value::Int(1), &setError) || setError != "Helper 스크립트에 없는 필드다: nope") {
        reason = "SetField 의 없는 필드 오류가 표시 이름을 보이지 않는다: " + setError;
        return false;
    }
    sched.Tick();
    const std::vector<loom::Diagnostic> errors = sched.TakeErrors();
    if (transitions.empty() || transitions.back() != "Helper") {
        reason = "상태 전환 트레이스가 표시 이름 Helper 를 보이지 않는다: " + (transitions.empty() ? std::string("(없음)") : transitions.back());
        return false;
    }
    const std::string where = std::format("인스턴스 {} (Helper, 상태 Boom)", inst);
    if (errors.size() != 1 || errors[0].where != where) {
        reason = "런타임 오류 위치가 표시 이름을 보이지 않는다: " + (errors.empty() ? std::string("(오류 없음)") : errors[0].where);
        return false;
    }
    return true;
}

// 스크립트 멤버 private 는 호스트가 소스의 이름으로 찾지 못한다(필드·상수, 생성할 때 필드 지정 포함). 인스펙터·트레이스는
// 함수·시그널의 표시 이름을 보인다. 내부 이름은 파일 순서와 상관없고, 바이트코드 왕복 뒤에도 조상 코드는 자기 private 멤버를 가리킨다
static bool TestPrivateScriptMembers(std::string& reason) {
    const std::string mob = R"(
script Mob {
    int _count = 0;
    const int LIMIT = 2;
    signal Ready;
    public int shown = -1;
    void Step() { _count += 1; }
    void Nap() { wait 1; }
    initial state Run {
        enter {
            track { wait Ready; shown = _count; }
            track {
                for (int i = 0; i < LIMIT; i++) Step();
                Nap();
                emit Ready;
            }
        }
    }
}
)";
    const std::string slime = R"(
script Slime : Mob {
    public int _count = 100;
    public const int LIMIT = 7;
    void Step() { _count = 0; }
}
)";
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::StringPool strings;
    const std::vector<loom::SourceUnit> forward = {{"Mob.loom", mob, 0}, {"Slime.loom", slime, 0}};
    const std::vector<loom::SourceUnit> backward = {{"Slime.loom", slime, 0}, {"Mob.loom", mob, 0}};
    loom::CompileOptions exportAll;
    exportAll.exportPrivateConstants = true;
    loom::CompileResult cr = loom::CompileUnits(forward, strings, host);
    loom::CompileResult reversed = loom::CompileUnits(backward, strings, host);
    loom::CompileResult exported = loom::CompileUnits(forward, strings, host, exportAll);
    if (!cr.module || !reversed.module || !exported.module) {
        reason = "컴파일 실패";
        return false;
    }
    auto scriptOf = [](const loom::Module& m, std::string_view name) -> const loom::ScriptInfo& {
        return m.scripts[static_cast<size_t>(m.FindScript(name))];
    };
    for (std::string_view name : {"Mob", "Slime"}) {
        const loom::ScriptInfo& a = scriptOf(*cr.module, name);
        const loom::ScriptInfo& b = scriptOf(*reversed.module, name);
        if (a.signals != b.signals || a.fields.size() != b.fields.size()) {
            reason = "파일 순서를 바꾸니 private 멤버의 내부 이름이 달라졌다";
            return false;
        }
        for (size_t i = 0; i < a.fields.size(); i++) {
            if (a.fields[i].name != b.fields[i].name) {
                reason = "파일 순서를 바꾸니 private 필드의 내부 이름이 달라졌다: " + a.fields[i].name;
                return false;
            }
        }
    }
    const loom::ScriptInfo& mobInfo = scriptOf(*cr.module, "Mob");
    const loom::ScriptInfo& slimeInfo = scriptOf(*cr.module, "Slime");
    if (mobInfo.FindField("_count") >= 0 || mobInfo.FindConstant("LIMIT") || mobInfo.FindField("shown") < 0) {
        reason = "호스트가 private 필드·상수를 소스의 이름으로 찾았다";
        return false;
    }
    if (slimeInfo.FindField("_count") < 0 || !slimeInfo.FindConstant("LIMIT")) {
        reason = "자손이 조상의 private 와 같은 이름으로 선언한 공용 멤버를 호스트가 찾지 못한다";
        return false;
    }
    const loom::ConstantInfo* limit = scriptOf(*exported.module, "Mob").FindConstant(loom::PrivateMemberName("Mob", "LIMIT"));
    if (!limit) {
        reason = "exportPrivateConstants 면 private 스크립트 상수가 내부 이름으로 남는다";
        return false;
    }
    const int64_t steps = limit->value.integer;  // 조상 코드가 자기 private Step 을 부른 횟수
    const int64_t slimeCount = slimeInfo.fields[static_cast<size_t>(slimeInfo.FindField("_count"))].initial.integer;

    const std::array<loom::FieldInit, 1> privateInit = {{{"_count", loom::Value::Int(5)}}};
    // 모듈 하나를 돌려 두 인스턴스가 조상 코드의 private 멤버로 센 값(shown)과 Slime 의 공용 _count 를 본다
    auto run = [&](const loom::Module& module, loom::StringPool& pool, std::string_view label) {
        loom::Scheduler sched(module, host, pool);
        std::vector<std::string> emitted;
        loom::TraceHooks hooks;
        hooks.onEmit = [&](int64_t, int, std::string_view sig) { emitted.emplace_back(sig); };
        sched.SetTraceHooks(std::move(hooks));
        if (sched.SpawnScript("Mob", privateInit).Ok()) {
            reason = std::format("{}: private 필드를 생성 필드 지정으로 덮어썼다", label);
            return false;
        }
        const int mobInst = sched.SpawnScript("Mob");
        const int slimeInst = sched.SpawnScript("Slime");
        if (sched.GetField(mobInst, "_count") || sched.SetField(mobInst, "_count", loom::Value::Int(9))) {
            reason = std::format("{}: 호스트가 private 필드를 이름으로 읽거나 썼다", label);
            return false;
        }
        sched.Tick();
        bool sawReady = false;
        bool sawNap = false;
        for (const loom::TrackSnapshot& snap : sched.InspectTracks(slimeInst)) {
            sawReady |= snap.state == loom::TrackState::SignalWaiting && snap.waitSignal == "Ready";
            sawNap |= snap.function == "Slime.Nap";
        }
        if (!sawReady || !sawNap) {
            reason = std::format("{}: 인스펙터가 private 시그널·함수를 표시 이름(Ready, Slime.Nap)으로 보이지 않는다", label);
            return false;
        }
        for (int i = 0; i < 3; i++) {
            sched.Tick();
        }
        const std::optional<loom::Value> mobShown = sched.GetField(mobInst, "shown");
        const std::optional<loom::Value> slimeShown = sched.GetField(slimeInst, "shown");
        const std::optional<loom::Value> slimeOwn = sched.GetField(slimeInst, "_count");
        if (!mobShown || !slimeShown || !slimeOwn || mobShown->integer != steps || slimeShown->integer != steps ||
            slimeOwn->integer != slimeCount) {
            reason = std::format("{}: 조상 코드가 자기 private 멤버 대신 자손의 같은 이름 멤버를 썼다", label);
            return false;
        }
        if (emitted.size() != 2 || emitted[0] != "Ready" || emitted[1] != "Ready") {
            reason = std::format("{}: 트레이스가 private 시그널을 표시 이름으로 보이지 않는다", label);
            return false;
        }
        return true;
    };
    if (!run(*cr.module, strings, "컴파일한 모듈")) {
        return false;
    }
    loom::StringPool loadedStrings;
    loom::DeserializeResult loaded = loom::DeserializeModule(loom::SerializeModule(*cr.module, strings), loadedStrings);
    if (!loaded.Ok()) {
        reason = "바이트코드 왕복 실패: " + loaded.error;
        return false;
    }
    return run(*loaded.module, loadedStrings, "바이트코드 왕복");
}

static bool TestCoreTraceAndInspector(std::string& reason) {
    const char* src = R"(
script Worker {
    public signal Ready;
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
    if (loom::DescribeTrackWait(snaps[1]) != "4t" || !loom::DescribeTrackWait(snaps[0]).empty()) {
        reason = "DescribeTrackWait 가 wait·합류 트랙을 기대대로 적지 않았다";
        return false;
    }

    sched.SendEvent(inst, "Ping", {});
    sched.Tick();
    snaps = sched.InspectTracks(inst);
    if (snaps.size() != 1 || snaps[0].state != loom::TrackState::HostWaiting || snaps[0].waitHost != "WaitAsync") {
        reason = "InspectTracks HostWaiting 스냅샷이 기대와 다르다";
        return false;
    }
    if (loom::DescribeTrackWait(snaps[0]) != "WaitAsync") {
        reason = "DescribeTrackWait 가 호스트 대기를 함수 이름으로 적지 않았다";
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

// 2계층 개발 도구: 추적 기록기, 호스트 매니페스트 덤프, 소스 변경 감지
static bool TestRuntimeTools(std::string& reason) {
    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    std::string err;
    if (!rt.LoadSource(R"(
script Lamp {
    signal Lit;
    initial state Off {
        on Toggle { go On; }
    }
    state On {
        enter { emit Lit; }
        on Toggle { go Off; }
    }
}
)",
                       err)) {
        reason = "추적용 스크립트 컴파일 실패: " + err;
        return false;
    }
    loom::TraceRecorder trace;
    rt.SetTraceHooks(trace.Hooks());
    const int inst = rt.Scheduler()->SpawnScript("Lamp");
    rt.Tick();
    rt.Scheduler()->SendEvent(inst, "Toggle", {});
    rt.Tick();
    const std::vector<std::string>& lines = trace.Lines();
    auto hasLine = [&](std::string_view line) { return std::find(lines.begin(), lines.end(), line) != lines.end(); };
    if (!hasLine("[1] #0 on Toggle (ok)") || !hasLine("[1] #0 Lamp: Off -> On") || !hasLine("[1] #0 emit Lit")) {
        reason = "TraceRecorder 가 이벤트·전환·시그널 줄을 기대 형식으로 남기지 않았다";
        return false;
    }
    const int second = rt.Scheduler()->SpawnScript("Lamp");
    rt.Scheduler()->Despawn(inst);
    if (rt.Scheduler()->LiveInstances() != std::vector<int>{second}) {
        reason = "LiveInstances 가 살아 있는 인스턴스만 돌려주지 않았다";
        return false;
    }
    loom::TraceRecorder capped(2);
    capped.Push("a");
    capped.Push("b");
    capped.Push("c");
    if (capped.Lines() != std::vector<std::string>{"b", "c"}) {
        reason = "TraceRecorder 가 최근 capacity 줄만 남기지 않았다";
        return false;
    }

    char arg0[] = "game";
    char arg1[] = "--dump-host";
    char arg2[] = "out.json";
    char* argvDump[] = {arg0, arg1, arg2};
    std::optional<fs::path> dumpPath = loom::FindDumpHostArg(3, argvDump);
    if (!dumpPath || *dumpPath != fs::path("out.json") || loom::FindDumpHostArg(2, argvDump)) {
        reason = "FindDumpHostArg 가 --dump-host 경로를 바르게 찾지 못했다";
        return false;
    }

    const fs::path dir = fs::temp_directory_path() / "loom_runtime_tools_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    // 등록 파일은 매니페스트 폴더 기준 상대 경로로 적는다
    const std::u8string manifestDir = fs::absolute(dir).generic_u8string();
    if (!loom::WriteHostManifest(rt.Host(), dir / "host_manifest.json", err) ||
        ReadAll(dir / "host_manifest.json") !=
            rt.Host().ExportManifestJson(loom::kDefaultTickRate, std::string(manifestDir.begin(), manifestDir.end()))) {
        reason = "WriteHostManifest 가 매니페스트를 그대로 쓰지 않았다: " + err;
        return false;
    }
    // 줄바꿈만 다른 같은 내용이면 파일을 건드리지 않고, 내용이 다르면 다시 쓴다
    const std::string written = ReadAll(dir / "host_manifest.json");
    std::string crlf;
    for (char c : written) {
        if (c == '\n') {
            crlf += '\r';
        }
        crlf += c;
    }
    std::ofstream(dir / "host_manifest.json", std::ios::binary | std::ios::trunc) << crlf;
    if (!loom::WriteHostManifest(rt.Host(), dir / "host_manifest.json", err) ||
        ReadAll(dir / "host_manifest.json") != crlf) {
        reason = "WriteHostManifest 가 줄바꿈만 다른 매니페스트를 다시 썼다";
        return false;
    }
    std::ofstream(dir / "host_manifest.json", std::ios::binary | std::ios::trunc) << "{}";
    if (!loom::WriteHostManifest(rt.Host(), dir / "host_manifest.json", err) ||
        ReadAll(dir / "host_manifest.json") != written) {
        reason = "WriteHostManifest 가 내용이 다른 매니페스트를 다시 쓰지 않았다";
        return false;
    }
    err.clear();
    if (loom::WriteHostManifest(rt.Host(), dir / "missing" / "host_manifest.json", err) || err.empty()) {
        reason = "WriteHostManifest 가 쓸 수 없는 경로를 실패로 알리지 않았다";
        return false;
    }

    auto writeFile = [](const fs::path& path, std::string_view text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    writeFile(dir / "a.loom", "a");
    loom::SourceWatcher watcher;
    watcher.Watch({dir, dir / "missing"});
    if (watcher.Poll()) {
        reason = "SourceWatcher 가 바뀌지 않은 폴더를 바뀌었다고 했다";
        return false;
    }
    writeFile(dir / "a.loom", "ab");
    if (!watcher.Poll() || watcher.Poll()) {
        reason = "SourceWatcher 가 파일 수정을 한 번만 알리지 않았다";
        return false;
    }
    writeFile(dir / "b.txt", "b");
    if (!watcher.Poll()) {
        reason = "SourceWatcher 가 새 파일을 알리지 않았다";
        return false;
    }
    fs::remove(dir / "b.txt", ec);
    if (!watcher.Poll() || watcher.Poll()) {
        reason = "SourceWatcher 가 지운 파일을 한 번만 알리지 않았다";
        return false;
    }
    fs::create_directories(dir / "sub", ec);
    writeFile(dir / "sub" / "c.loom", "c");
    if (!watcher.Poll() || watcher.Poll()) {
        reason = "SourceWatcher 가 하위 폴더의 새 파일을 한 번만 알리지 않았다";
        return false;
    }
    writeFile(dir / "sub" / "c.loom", "cd");
    if (!watcher.Poll()) {
        reason = "SourceWatcher 가 하위 폴더 파일 수정을 알리지 않았다";
        return false;
    }
    fs::remove_all(dir, ec);
    return true;
}

// 런타임 오류 싱크는 오류마다 한 번 불리고, FormatRuntimeError 는 깊은 호출 스택을 줄여 몇 줄로 적는다
static bool TestRuntimeErrorSink(std::string& reason) {
    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    std::string err;
    // 끝나지 않는 재귀라 호출 깊이 제한에서 런타임 오류가 난다
    if (!rt.LoadSource(R"(
int Down(int n) { return Down(n + 1); }
script Deep {
    initial state A {
        enter { int x = Down(0); }
    }
}
)",
                       err)) {
        reason = "재귀 스크립트 컴파일 실패: " + err;
        return false;
    }
    std::vector<loom::Diagnostic> seen;
    rt.SetRuntimeErrorSink([&](const loom::Diagnostic& d) { seen.push_back(d); });
    rt.Scheduler()->SpawnScript("Deep");
    rt.Tick();
    rt.Tick();
    if (seen.size() != 1 || rt.RuntimeErrors().size() != 1 || seen[0].message != rt.RuntimeErrors()[0].message) {
        reason = "싱크가 런타임 오류마다 한 번 불리지 않았다: " + std::to_string(seen.size());
        return false;
    }
    const loom::Diagnostic& d = seen[0];
    const std::string text = loom::FormatRuntimeError(d);
    const size_t lines = static_cast<size_t>(std::count(text.begin(), text.end(), '\n')) + 1;
    // 첫 줄은 FormatDiagnostic, 스택은 맨 위 5단·생략 줄·맨 아래 5단, 그리고 난 곳 한 줄이다
    const size_t expectedLines = 1 + 5 + 1 + 5 + (d.where.empty() ? 0 : 1);
    if (d.stack.size() <= 11 || text.rfind(loom::FormatDiagnostic(d) + "\n", 0) != 0 || lines != expectedLines ||
        text.find(std::to_string(d.stack.size() - 10) + "단 생략") == std::string::npos) {
        reason = "FormatRuntimeError 가 깊은 스택을 줄여 적지 않았다:\n" + text;
        return false;
    }
    return true;
}

// ReadFolderFiles: 하위 폴더까지 상대 경로 바이트 순 정렬, 확장자 거르기, 점 폴더 건너뛰기, 실패 사유와 out 보존
static bool TestReadFolderFiles(std::string& reason) {
    const fs::path dir = fs::temp_directory_path() / "loom_read_folder_files_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "sub.loom", ec);
    fs::create_directories(dir / "Enemies", ec);
    fs::create_directories(dir / ".hidden", ec);
    auto writeFile = [](const fs::path& path, std::string_view text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    // 대소문자를 섞어 NTFS 순회 순서(대소문자 무시 a, B)와 바이트 순서(B, a)가 다르게 한다
    writeFile(dir / "a.loom", "ay");
    writeFile(dir / "B.loom", "bee");
    writeFile(dir / "c.txt", "sea");
    // 하위 폴더 파일은 상대 경로로 정렬된다('B' < 'E' < 'a'). 점으로 시작하는 폴더는 읽지 않는다
    writeFile(dir / "Enemies" / "walker.loom", "walk");
    writeFile(dir / ".hidden" / "skip.loom", "skip");
    auto fail = [&](std::string why) {
        reason = std::move(why);
        fs::remove_all(dir, ec);
        return false;
    };
    std::vector<loom::FolderFile> files;
    std::string err;
    if (!loom::ReadFolderFiles(dir, ".loom", "스크립트", files, err) || files.size() != 3 || files[0].name != "B.loom" ||
        files[0].text != "bee" || files[1].name != "Enemies/walker.loom" || files[1].text != "walk" || files[2].name != "a.loom" ||
        files[2].text != "ay") {
        return fail("ReadFolderFiles 가 .loom 일반 파일만 하위 폴더까지 상대 경로 바이트 순으로 읽지 않았다: " + err);
    }
    err.clear();
    if (loom::ReadFolderFiles(dir, ".json", "데이터", files, err) || files.size() != 3 ||
        err.find("데이터") == std::string::npos) {
        return fail("맞는 파일이 없을 때 실패하지 않았거나 out 을 바꿨거나 사유에 이름이 없다: " + err);
    }
    err.clear();
    if (loom::ReadFolderFiles(dir / "missing", ".loom", "스크립트", files, err) || files.size() != 3 ||
        err.find("스크립트") == std::string::npos) {
        return fail("없는 폴더에서 실패하지 않았거나 out 을 바꿨거나 사유에 이름이 없다: " + err);
    }
    fs::remove_all(dir, ec);
    return true;
}

// ScriptRuntime::LoadDirectory 의 mods: 같은 상대 경로는 뒤 폴더 것이 이기고 새 파일은 더해지며, 모드 파일 오류에는 모드 폴더 경로가 보인다.
// 돌던 모듈이 있으면 깨진 모드는 실패로 끝나 모듈을 그대로 두고, 첫 로드에서는 모드를 빼고 읽은 뒤 모드 오류와 바꾼 파일을 남긴다
static bool TestLoadDirectoryMods(std::string& reason) {
    const fs::path root = fs::temp_directory_path() / "loom_load_directory_mods_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path base = root / "Scripts";
    const fs::path modA = root / "Mods" / "A" / "Scripts";
    const fs::path modB = root / "Mods" / "B" / "Scripts";
    const fs::path broken = root / "Mods" / "C" / "Scripts";
    for (const fs::path& d : {base / "Enemies", modA / "Enemies", modB, broken}) {
        fs::create_directories(d, ec);
    }
    auto writeFile = [](const fs::path& path, std::string_view text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    auto script = [](std::string_view name) { return "script " + std::string(name) + " {\n    initial state Idle {\n    }\n}\n"; };
    writeFile(base / "Player.loom", script("Player"));
    writeFile(base / "Enemies" / "Walker.loom", script("Walker"));
    writeFile(modA / "Enemies" / "Walker.loom", script("WalkerA"));  // 기본 파일을 바꾼다
    writeFile(modA / "Bat.loom", script("Bat"));                     // 새 파일
    writeFile(modB / "Bat.loom", script("BatB"));                    // 앞 모드의 파일을 바꾼다
    writeFile(broken / "Bad.loom", "script Bad {\n");
    auto fail = [&](std::string why) {
        reason = std::move(why);
        fs::remove_all(root, ec);
        return false;
    };

    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    std::string err;
    const std::vector<fs::path> mods{modA, modB};
    if (!rt.LoadDirectory(base, err, 60, loom::ReadFolderFiles, mods) || !err.empty()) {
        return fail("모드 두 개를 얹은 읽기가 실패했다: " + err);
    }
    const loom::Module* module = rt.Module();
    if (module->FindScript("Player") < 0 || module->FindScript("Walker") >= 0 || module->FindScript("WalkerA") < 0 ||
        module->FindScript("Bat") >= 0 || module->FindScript("BatB") < 0) {
        return fail("같은 상대 경로는 뒤 폴더 파일로 바꾸고 새 파일은 더해야 한다");
    }
    const std::vector<fs::path> brokenMods{modA, broken};
    if (rt.LoadDirectory(base, err, 60, loom::ReadFolderFiles, brokenMods) || rt.Module() != module ||
        err.find("Mods/C/Scripts/Bad.loom") == std::string::npos) {
        return fail("돌던 모듈이 있을 때 깨진 모드는 실패하고 모듈을 두며 오류에 모드 파일 경로가 보여야 한다: " + err);
    }

    loom::ScriptRuntime fresh;
    loom::AddStandardLibrary(fresh.Host());
    err.clear();
    if (!fresh.LoadDirectory(base, err, 60, loom::ReadFolderFiles, brokenMods) || !fresh.Module() ||
        fresh.Module()->FindScript("WalkerA") < 0 || fresh.Module()->FindScript("Bad") >= 0 ||
        err.find("모드를 빼고") == std::string::npos || err.find("Bad.loom") == std::string::npos) {
        return fail("첫 로드에서 정상 모드(A)는 살리고 깨진 모드(C)만 격리해야 한다: " + err);
    }
    const loom::ScriptLoadReport& rep = fresh.LastLoadReport();
    if (!rep.ok || !rep.anyModFailed || rep.mods.size() != 2 || !rep.mods[0].loaded || rep.mods[1].loaded ||
        rep.mods[0].replacedFiles != std::vector<std::string>{"Enemies/Walker.loom"}) {
        return fail("LastLoadReport 가 모드별 격리 상태와 바꾼 파일을 정확히 담아야 한다");
    }
    fs::remove_all(root, ec);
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

static bool TestSpawnScriptFields(std::string& reason) {
    loom::Host host;
    std::vector<std::string> logs;
    host.Bind("Record", [&](loom::HostSelf self, std::string msg) {
        logs.push_back(std::to_string(self.id) + ":" + msg);
    });

    const char* source = R"(
script Unit {
    public int hp = 10;
    public float speed = 1.5;
    public bool elite = false;
    public string tag = "none";
    public vec2 home = vec2(0, 0);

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
    public object peer = nil;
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
    public object minion = nil;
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
    public int hp = 10;
    public float speed = 1.5;
    public string name = "hero";
    public vec2 pos = vec2(1, 2);
    public object target = nil;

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
    public int result = 0;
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
    loom::FixedLoop loop(60, 3);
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
    if (loop.Alpha() > 1e-4f) {
        reason = "상한까지 따라잡은 뒤 보간 비율이 0 이 아님";
        return false;
    }
    // 틱 길이보다 짧은 프레임은 틱 없이 비율만 쌓고, 한 틱을 넘기면 남은 시간이 비율이 된다
    const float tick = loop.FixedDt();
    if (loop.Advance(tick * 0.25f, [&]() { steps++; }) != 0 || std::abs(loop.Alpha() - 0.25f) > 1e-4f) {
        reason = "틱 미만 프레임의 보간 비율 불일치";
        return false;
    }
    if (loop.Advance(tick * 1.5f, [&]() { steps++; }) != 1 || std::abs(loop.Alpha() - 0.75f) > 1e-4f) {
        reason = "틱을 넘긴 프레임의 보간 비율 불일치";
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

    // 디버그 시간 조절: 멈춤이면 밀린 걸음만 한 틱씩, 아니면 배속을 쌓아 1 이 찰 때마다 한 틱
    framework::DebugTimeControl time;
    time.paused = true;
    time.pendingStepTicks = 2;
    const int pausedSteps[] = {time.ConsumeSteps(), time.ConsumeSteps(), time.ConsumeSteps()};
    time.paused = false;
    time.timeScale = 0.5f;
    const int halfSteps[] = {time.ConsumeSteps(), time.ConsumeSteps()};
    time.timeScale = 2.0f;
    const int doubleSteps = time.ConsumeSteps();
    if (pausedSteps[0] != 1 || pausedSteps[1] != 1 || pausedSteps[2] != 0 || halfSteps[0] + halfSteps[1] != 1 ||
        doubleSteps != 2) {
        reason = "DebugTimeControl::ConsumeSteps 가 멈춤·배속을 기대대로 세지 않았다";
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
                public int id = 0;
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

bool TestFlushEventsInsideTick(std::string& reason) {
    loom::Host host;
    loom::Scheduler* schedPtr = nullptr;
    int targetId = -1;
    host.Bind("FlushAndDespawn", [&]() {
        schedPtr->FlushEvents();
        if (targetId >= 0) {
            schedPtr->Despawn(targetId);
            targetId = -1;
        }
    });

    const char* source = R"(
script Target {
    initial state Run {
        update { }
    }
}
script Caller {
    initial state Run {
        enter {
            FlushAndDespawn();
        }
    }
}
)";
    loom::StringPool strings;
    loom::CompileResult compiled = loom::CompileSource(source, strings, host);
    if (!compiled.module) {
        reason = "FlushEvents 테스트 컴파일 실패";
        return false;
    }
    loom::Scheduler sched(*compiled.module, host, strings);
    schedPtr = &sched;
    targetId = sched.SpawnScript("Target");
    sched.SpawnScript("Caller");
    sched.Tick();
    sched.Tick();
    if (!sched.TakeErrors().empty()) {
        reason = "FlushEvents 중 런타임 오류 발생";
        return false;
    }
    return true;
}

// namespace + private 격리, 한정 호출/상수/배열/enum/record/상속/효과 추론을 검증한다
static bool TestNamespaceAndPrivate(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    int64_t lastSum = 0;
    host.Bind("Record(v)", [&](int64_t v) { lastSum = v; });

    const std::string baseSrc = R"(
script BaseMob {
    public int hp = 10;
    initial state Idle { }
}
private const int SECRET = 100;
private int LocalMul(int x) { return x * 2; }
)";
    const std::string modASrc = R"(
namespace ModA;
enum Kind { Fast = 3, Heavy = 7 }
record Stat { int dmg; }
const int BONUS = 5;
const int[] TABLE = { 10, 20, 30 };
private const int SECRET = 1;
private int LocalMul(int x) { return x + SECRET; }
int Compute(Kind k) { return LocalMul(BONUS) + k + TABLE[1] + TABLE.Length; }
void SlowHelper() { wait 1; }
script Laser : BaseMob {
    int dmg = BONUS;
    initial state Ready { }
}
)";
    const std::string modBSrc = R"(
namespace ModB;
enum Kind { Fast = 9 }
const int BONUS = 40;
private const int SECRET = 2;
private int LocalMul(int x) { return x + SECRET; }
int Compute() { return LocalMul(BONUS); }
script Laser : ModA.Laser {
    override initial state Ready { }
}
)";
    const std::string mainSrc = R"(
const ModA.Stat S = { dmg = ModA.BONUS };
script Runner {
    initial state Go {
        enter {
            ModA.Stat s = S;
            Record(ModA.Compute(ModA.Kind.Heavy) + ModB.Compute() + ModA.TABLE[2] + s.dmg);
        }
    }
}
)";
    const std::vector<loom::SourceUnit> units{
        {"Base.loom", baseSrc, 0},
        {"ModA.loom", modASrc, 1},
        {"ModB.loom", modBSrc, 2},
        {"Main.loom", mainSrc, 2},
    };
    loom::StringPool strings;
    loom::CompileResult res = loom::CompileUnits(units, strings, host);
    if (!res.module) {
        reason = "namespace/private 컴파일 실패: " + (res.diagnostics.empty() ? "" : res.diagnostics[0].message);
        return false;
    }
    if (res.module->FindScript("ModA.Laser") < 0 || res.module->FindScript("ModB.Laser") < 0) {
        reason = "네임스페이스 스크립트 정규 이름이 등록되어야 한다";
        return false;
    }
    if (res.module->FindConstant("SECRET") != nullptr) {
        reason = "private 상수는 Module::constants 로 내보내면 안 된다";
        return false;
    }
    auto sched = loom::Scheduler::Create(*res.module, host, strings);
    sched->SpawnScript("Runner");
    sched->Tick();
    // ModA.Compute(7) = (5+1)+7+20+3 = 36, ModB.Compute() = 40+2 = 42, ModA.TABLE[2] = 30, s.dmg = 5 -> 113
    if (lastSum != 113) {
        reason = "namespace/private 계산 결과가 다르다: " + std::to_string(lastSum);
        return false;
    }

    // 다른 파일에서 private 접근 금지 확인
    const std::string badPriv = "Record(ModA.SECRET);";
    const std::vector<loom::SourceUnit> badPrivUnits{{"ModA.loom", modASrc, 1}, {"Bad.loom", badPriv, 0}};
    loom::StringPool s2;
    if (loom::CompileUnits(badPrivUnits, s2, host).module != nullptr) {
        reason = "다른 파일에서 private 심볼 접근이 막혀야 한다";
        return false;
    }

    // 한정 호출 ModA.SlowHelper() 도 update 에서 멈춤 효과 추론에 걸려야 한다
    const std::string badEffect = R"(
script BadUp {
    initial state S {
        update { ModA.SlowHelper(); }
    }
}
)";
    const std::vector<loom::SourceUnit> badEffUnits{{"ModA.loom", modASrc, 1}, {"BadEff.loom", badEffect, 0}};
    loom::StringPool s3;
    if (loom::CompileUnits(badEffUnits, s3, host).module != nullptr) {
        reason = "네임스페이스 한정 호출의 wait 효과 추론이 update 에서 막혀야 한다";
        return false;
    }
    return true;
}

// 서로 다른 파일에서 심볼 이름이 겹칠 때 최초 정의 위치가 진단에 포함되는지, 기본 파일과 모드 파일이 겹치면 파일 이름 순서와
// 상관없이 모드 쪽 선언이 오류를 받는지 검증한다
static bool TestDuplicateOriginDiag(std::string& reason) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    const std::string a = "script Shared {\n    initial state Idle {}\n}\n";
    const std::string b = "\nscript Shared {\n    initial state Idle {}\n}\n";
    const std::vector<loom::SourceUnit> units{{"Mods/A/Scripts/One.loom", a, 1}, {"Mods/B/Scripts/Two.loom", b, 2}};
    loom::StringPool strings;
    loom::CompileResult res = loom::CompileUnits(units, strings, host);
    if (res.module || res.diagnostics.empty()) {
        reason = "중복 스크립트 오류가 나야 한다";
        return false;
    }
    const std::string& msg = res.diagnostics[0].message;
    if (msg.find("먼저 정의: Mods/A/Scripts/One.loom:1") == std::string::npos) {
        reason = "최초 정의 파일과 줄 번호가 누락되었다: " + msg;
        return false;
    }

    // 모드 파일이 이름 순서로 기본 파일보다 앞에 와도 기본 선언을 먼저 모은다
    const std::vector<loom::SourceUnit> modFirst{{"Mods/A/Scripts/A.loom", b, 1}, {"Scripts/Z.loom", a, 0}};
    loom::StringPool layered;
    loom::CompileResult res2 = loom::CompileUnits(modFirst, layered, host);
    if (res2.module || res2.diagnostics.empty()) {
        reason = "기본과 모드의 중복 스크립트 오류가 나야 한다";
        return false;
    }
    const loom::Diagnostic& d = res2.diagnostics[0];
    if (d.file != "Mods/A/Scripts/A.loom" || d.message.find("먼저 정의: Scripts/Z.loom:1") == std::string::npos) {
        reason = "기본과 겹친 이름은 모드 파일의 선언이 오류를 받아야 한다: " + d.file + ": " + d.message;
        return false;
    }
    return true;
}

// OverlayByName: 정확히 같은 경로만 위 층 것으로 바꾸고 바꾼 기록을 남긴다. 대소문자만 다른 경로는 층이 같든 다르든 다른 항목이다
static bool TestOverlayByName(std::string& reason) {
    struct Item {
        std::string name;
        int val = 0;
    };
    std::vector<std::vector<Item>> layers{
        {{"A.loom", 1}, {"a.loom", 2}, {"Chips/ChipFrost.loom", 3}},
        {{"a.loom", 4}, {"Chips/chipfrost.loom", 5}, {"New.loom", 6}},
    };
    std::vector<loom::OverlayOverwrite> overwrites;
    const std::vector<Item> merged = loom::OverlayByName(std::move(layers), &overwrites);
    std::string got;
    for (const Item& item : merged) {
        got += item.name + "=" + std::to_string(item.val) + " ";
    }
    if (got != "A.loom=1 Chips/ChipFrost.loom=3 Chips/chipfrost.loom=5 New.loom=6 a.loom=4 ") {
        reason = "정확히 같은 경로만 바꾸고 대소문자만 다른 경로는 따로 둔 채 바이트 순서여야 한다: " + got;
        return false;
    }
    if (overwrites.size() != 1 || overwrites[0].name != "a.loom" || overwrites[0].layer != 1) {
        reason = "바꾼 기록은 a.loom 하나(1 번 층)여야 한다";
        return false;
    }
    return true;
}

// CheckModOverlay: 정확히 같은 경로 바꾸기(기본·앞 모드 위)는 정상이고 대소문자만 다른 경로는 그 파일의 오류이며 앞선 층의 경로를 보인다.
// 오류 층은 뒤 층을 검사할 때 없는 것으로 보고, 같은 층 대소문자 쌍은 오류가 아니며, 앞선 층에 쌍이 있어도 정확히 같은 경로는 바꾼다
static bool TestCheckModOverlay(std::string& reason) {
    auto expect = [&reason](bool ok, std::string_view why) {
        if (!ok) {
            reason += reason.empty() ? "" : " / ";
            reason += why;
        }
    };
    auto summary = [](const std::vector<loom::ModOverlayIssue>& issues) {
        std::string out;
        for (const loom::ModOverlayIssue& issue : issues) {
            out += "[" + issue.file + "] " + issue.message + " ";
        }
        return out;
    };
    // 하나뿐인 오류가 파일 file 을 가리키고 메시지가 message 인가
    auto single = [](const std::vector<loom::ModOverlayIssue>& issues, std::string_view file, std::string_view message) {
        return issues.size() == 1 && issues[0].file == file && issues[0].message == message;
    };
    const std::vector<std::vector<std::string>> layers{
        {"Boss.loom", "Core.loom", "Sub/Wave.loom"},
        {"Boss.loom", "Fresh.loom"},      // 1: 기본 파일 바꾸기와 새 파일
        {"Extra.loom", "sub/wave.loom"},  // 2: 대소문자만 다름
        {"extra.loom"},                   // 3: 빠진 2 의 Extra.loom 과는 겹치지 않는다
        {"Boss.loom", "Fresh.loom"},      // 4: 1 이 바꾼 기본 파일과 1 의 새 파일을 다시 바꾼다
        {"EXTRA.loom"},                   // 5: 받아들인 3 의 extra.loom 과 대소문자만 다르다
    };
    const std::vector<std::vector<loom::ModOverlayIssue>> issues = loom::CheckModOverlay(layers);
    if (issues.size() != layers.size()) {
        reason = "층마다 오류 목록이 하나씩 있어야 한다";
        return false;
    }
    expect(issues[0].empty() && issues[1].empty(), "기본 파일 바꾸기와 새 파일은 정상이다: " + summary(issues[1]));
    expect(single(issues[2], "sub/wave.loom", "앞선 층의 파일과 대소문자만 다르다: sub/wave.loom (앞선 층: Sub/Wave.loom)"),
           "대소문자만 다른 경로는 그 파일의 오류이고 앞선 층의 경로를 보여야 한다: " + summary(issues[2]));
    expect(issues[3].empty(), "오류로 빠진 모드의 파일과는 대소문자를 견주지 않는다: " + summary(issues[3]));
    expect(issues[4].empty(), "두 모드가 같은 파일을 바꾸는 것과 앞 모드의 새 파일을 바꾸는 것은 정상이다: " + summary(issues[4]));
    expect(single(issues[5], "EXTRA.loom", "앞선 층의 파일과 대소문자만 다르다: EXTRA.loom (앞선 층: extra.loom)"),
           "받아들인 앞 모드의 파일과도 대소문자를 견준다: " + summary(issues[5]));

    // 같은 층의 대소문자 쌍은 오류가 아니고, 앞선 층에 대소문자 쌍이 있어도 정확히 같은 경로는 바꿀 수 있다.
    // 앞선 층에 같은 소문자 키가 여럿이면 바이트 순서로 가장 앞선 경로를 보인다
    const std::vector<std::vector<std::string>> pairs{
        {"a.loom", "A.loom"},
        {"a.loom"},
        {"Extra.loom", "extra.loom"},
        {"A.LOOM"},
    };
    const std::vector<std::vector<loom::ModOverlayIssue>> pairIssues = loom::CheckModOverlay(pairs);
    expect(pairIssues.size() == 4 && pairIssues[1].empty() && pairIssues[2].empty(),
           "같은 층 대소문자 쌍과 정확히 같은 경로 바꾸기는 정상이다");
    expect(pairIssues.size() == 4 &&
               single(pairIssues[3], "A.LOOM", "앞선 층의 파일과 대소문자만 다르다: A.LOOM (앞선 층: A.loom)"),
           "앞선 층의 대소문자 쌍 가운데 바이트 순서로 앞선 경로를 보여야 한다: " + summary(pairIssues[3]));
    return reason.empty();
}

// 가짜 리더 모드 테스트의 층 열쇠: 모드 하위 폴더(<뿌리>/<모드>/Scripts)는 모드 이름, 그 밖은 경로 그대로다
static std::string FakeModLayerKey(const fs::path& dir) {
    return dir.filename() == "Scripts" ? dir.parent_path().filename().generic_string() : dir.generic_string();
}

// 모드 대소문자 오류를 런타임이 컴파일 오류처럼 다루는지 본다: 첫 로드는 대소문자 오류 모드를 빼고 그 모드를 없는 것으로 다음 모드를
// 검사하며, 앞 모드가 컴파일로 빠지면 그 모드와 대소문자만 달라 빠졌던 모드는 살린다. 두 모드가 같은 파일을 바꾸면 오류 없이 뒤 모드
// 것이 남고 둘 다 바꾼 기록이 있다
static bool TestModOverlayRuntime(std::string& reason) {
    const fs::path root = fs::temp_directory_path() / "loom_mod_overlay_runtime_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    auto writeFile = [&](const fs::path& path, std::string_view text) {
        fs::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    auto script = [](std::string_view name) { return "script " + std::string(name) + " { initial state Idle {} }\n"; };
    const fs::path base = root / "Scripts";
    auto modDir = [&](std::string_view name) { return root / "Mods" / std::string(name) / "Scripts"; };
    writeFile(base / "Core.loom", script("Core"));
    writeFile(modDir("M1") / "Foo.loom", script("Foo1"));
    writeFile(modDir("M1") / "Bad.loom", "script Bad {\n");
    writeFile(modDir("M2") / "foo.loom", script("Foo2"));        // 컴파일로 빠질 M1 의 Foo.loom 과 대소문자만 다르다
    writeFile(modDir("M3") / "core.loom", script("CoreCase"));  // 기본 Core.loom 과 대소문자만 다르다
    writeFile(modDir("M3") / "Extra.loom", script("Extra3"));
    writeFile(modDir("M4") / "extra.loom", script("Extra4"));  // 빠진 M3 의 Extra.loom 과는 견주지 않는다
    writeFile(modDir("R1") / "Core.loom", script("CoreR1"));
    writeFile(modDir("R2") / "Core.loom", script("CoreR2"));
    auto expect = [&reason](bool ok, std::string_view why) {
        if (!ok) {
            reason += reason.empty() ? "" : " / ";
            reason += why;
        }
    };

    loom::ScriptRuntime chain;
    loom::AddStandardLibrary(chain.Host());
    loom::ScriptLoadReport rep;
    const std::vector<fs::path> chainMods{modDir("M1"), modDir("M2"), modDir("M3"), modDir("M4")};
    if (!chain.LoadDirectoryWithReport(base, chainMods, rep, 60, loom::ReadFolderFiles, false)) {
        fs::remove_all(root, ec);
        reason = "첫 로드가 실패했다: " + rep.error;
        return false;
    }
    expect(rep.anyModFailed && !rep.mods[0].loaded && rep.mods[1].loaded && !rep.mods[2].loaded && rep.mods[3].loaded,
           "M1(컴파일)·M3(대소문자)만 빠지고 M2·M4 는 살아야 한다: " + rep.error);
    expect(rep.mods[0].error.find("Bad.loom") != std::string::npos && rep.mods[1].error.empty() && rep.mods[3].error.empty(),
           "M1 의 사유는 컴파일 오류이고 살아난 M2 와 M4 는 사유가 없다: " + rep.mods[0].error + " / " + rep.mods[1].error);
    expect(rep.mods[2].error == "앞선 층의 파일과 대소문자만 다르다: core.loom (앞선 층: Core.loom)",
           "M3 의 사유는 대소문자 오류다: " + rep.mods[2].error);
    const loom::Module* m = chain.Module();
    expect(m->FindScript("Foo2") >= 0 && m->FindScript("Extra4") >= 0 && m->FindScript("Core") >= 0 && m->FindScript("Foo1") < 0 &&
               m->FindScript("CoreCase") < 0 && m->FindScript("Extra3") < 0,
           "M2 의 foo.loom, M4 의 extra.loom, 기본 Core.loom 만 모듈에 들어가야 한다");

    loom::ScriptRuntime twice;
    loom::AddStandardLibrary(twice.Host());
    const std::vector<fs::path> replaceMods{modDir("R1"), modDir("R2")};
    std::string err;
    expect(twice.LoadDirectory(base, err, 60, loom::ReadFolderFiles, replaceMods) && err.empty() &&
               twice.Module()->FindScript("CoreR2") >= 0 && twice.Module()->FindScript("CoreR1") < 0 &&
               twice.Module()->FindScript("Core") < 0,
           "두 모드가 같은 파일을 바꾸면 오류 없이 뒤 모드 것이 남아야 한다: " + err);
    const loom::ScriptLoadReport& last = twice.LastLoadReport();
    expect(last.mods.size() == 2 && last.mods[0].replacedFiles == std::vector<std::string>{"Core.loom"} &&
               last.mods[1].replacedFiles == std::vector<std::string>{"Core.loom"},
           "두 모드 모두 바꾼 파일 기록에 Core.loom 이 남아야 한다");
    fs::remove_all(root, ec);
    return reason.empty();
}

// 모드 3개 중 중간 모드만 충돌/오류가 날 때 1·3번 모드는 살아남고 2번만 격리되는지 검증한다
static bool TestLoadDirectoryIsolation(std::string& reason) {
    const fs::path root = fs::temp_directory_path() / "loom_isolation_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path base = root / "Scripts";
    const fs::path mod1 = root / "Mods" / "M1" / "Scripts";
    const fs::path mod2 = root / "Mods" / "M2" / "Scripts";
    const fs::path mod3 = root / "Mods" / "M3" / "Scripts";
    for (const fs::path& d : {base, mod1, mod2, mod3}) {
        fs::create_directories(d, ec);
    }
    auto writeFile = [](const fs::path& p, std::string_view s) {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(s.data(), static_cast<std::streamsize>(s.size()));
    };
    writeFile(base / "Core.loom", "script Core { initial state Idle {} }\n");
    writeFile(mod1 / "Alpha.loom", "script Alpha { initial state Idle {} }\n");
    writeFile(mod2 / "Clash.loom", "script Alpha { initial state Idle {} }\n");  // mod1 과 이름 충돌
    writeFile(mod3 / "Gamma.loom", "script Gamma { initial state Idle {} }\n");

    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    loom::ScriptLoadReport rep;
    const std::vector<fs::path> mods{mod1, mod2, mod3};
    if (!rt.LoadDirectoryWithReport(base, mods, rep, 60, loom::ReadFolderFiles, true)) {
        fs::remove_all(root, ec);
        reason = "격리 로드가 실패했다: " + rep.error;
        return false;
    }
    if (!rep.ok || !rep.anyModFailed || rep.mods.size() != 3 || !rep.mods[0].loaded || rep.mods[1].loaded ||
        !rep.mods[2].loaded) {
        fs::remove_all(root, ec);
        reason = "M1·M3 만 로드되고 M2 만 격리되어야 한다";
        return false;
    }
    if (rt.Module()->FindScript("Alpha") < 0 || rt.Module()->FindScript("Gamma") < 0) {
        fs::remove_all(root, ec);
        reason = "정상 모드의 스크립트가 모듈에 남아야 한다";
        return false;
    }
    if (rep.mods[1].error.find("먼저 정의:") == std::string::npos) {
        fs::remove_all(root, ec);
        reason = "격리된 모드의 오류에 최초 정의 위치가 포함되어야 한다: " + rep.mods[1].error;
        return false;
    }
    fs::remove_all(root, ec);
    return true;
}

// 네임스페이스·격리 로드의 세부 엣지케이스(효과 섀도잉, 해석 타입 비교, 리포트 인덱스/플래그)를 검증한다
static bool TestModEdgeCases(std::string& reason) {
    // 1) 네임스페이스 이름과 같은 object 인자/지역 변수의 Wait* 호스트 메서드 호출이 update 에서 막혀야 한다
    {
        loom::Host host;
        loom::AddStandardLibrary(host);
        loom::HostFunction waitObj;
        waitObj.name = "WaitObj";
        waitObj.params = {loom::HostType::Object};
        waitObj.objectMember = true;
        waitObj.waits = true;
        waitObj.callback = [](loom::HostCall&, std::string&) { return true; };
        host.Add(std::move(waitObj));

        const std::string nsSrc = "namespace Target;\nvoid Ping() {}\n";
        const std::string callerSrc = R"(
void RunWait(object Target) { Target.WaitObj(); }
script S {
    initial state Idle {
        update { RunWait(self); }
    }
}
)";
        loom::StringPool strings;
        const std::vector<loom::SourceUnit> units{{"Ns.loom", nsSrc, 0}, {"Caller.loom", callerSrc, 0}};
        if (loom::CompileUnits(units, strings, host).module != nullptr) {
            reason = "네임스페이스와 동명인 object 변수의 Wait* 메서드 호출이 update 에서 막혀야 한다";
            return false;
        }
    }

    // 2) 상속으로 다시 선언한 필드·함수의 타입은 네임스페이스 안(Stat)과 바깥(ModA.Stat)에서 같은 타입이면 허용하고,
    //    다른 네임스페이스의 동명 타입은 거부해야 한다
    {
        loom::Host host;
        loom::AddStandardLibrary(host);
        const std::string modA = R"(
namespace ModA;
record Stat { int dmg; }
const Stat DEF = { dmg = 5 };
script Base {
    public Stat s = DEF;
    public void Use(Stat x) {}
    initial state Idle {}
}
)";
        const std::string modB = R"(
namespace ModB;
record Stat { int dmg; }
const Stat DEF_B = { dmg = 9 };
script BadSub : ModA.Base {
    override Stat s = DEF_B;
    override initial state Idle {}
}
)";
        const std::string goodSub = R"(
script GoodSub : ModA.Base {
    override ModA.Stat s = ModA.DEF;
    override void Use(ModA.Stat x) {}
    override initial state Idle {}
}
)";
        loom::StringPool s1;
        if (!loom::CompileUnits(std::vector<loom::SourceUnit>{{"A.loom", modA, 0}, {"G.loom", goodSub, 0}}, s1, host)
                 .module) {
            reason = "네임스페이스 내부 타입 Stat 을 외부 자식에서 ModA.Stat 으로 다시 선언할 수 있어야 한다";
            return false;
        }
        loom::StringPool s2;
        if (loom::CompileUnits(std::vector<loom::SourceUnit>{{"A.loom", modA, 0}, {"B.loom", modB, 0}}, s2, host)
                .module != nullptr) {
            reason = "다른 네임스페이스의 동명 타입 Stat 으로 필드를 덮어쓰면 거부되어야 한다";
            return false;
        }
    }

    // 3) 격리 경로의 모드 인덱스 보존(앞 모드가 빠져도 뒤 모드의 replacedFiles·error 가 제 자리에 남는다), 같은 층 대소문자 쌍,
    //    핫 리로드 베이스 오류 anyModFailed
    {
        static bool gBreakBase = false;
        gBreakBase = false;
        const fs::path root = "mods";
        auto fakeRead = [](const fs::path& dir, std::string_view, std::string_view, std::vector<loom::FolderFile>& out,
                           std::string&) -> bool {
            const std::string key = FakeModLayerKey(dir);
            if (key == "base") {
                out.push_back(
                    {"Core.loom", gBreakBase ? "script Core { ??? }" : "script Core { initial state Idle {} }\n"});
                return true;
            }
            if (key == "mod1") {
                out.push_back({"Bad.loom", "script Bad { ??? }\n"});
                return true;
            }
            if (key == "mod2") {
                // base 의 Core.loom 을 바꾸고, 같은 층 안에 대소문자만 다른 두 파일이 있다
                out.push_back({"Core.loom", "script CoreMod { initial state Idle {} }\n"});
                out.push_back({"Extra.loom", "script ExtraA { initial state Idle {} }\n"});
                out.push_back({"extra.loom", "script ExtraB { initial state Idle {} }\n"});
                return true;
            }
            if (key == "mod3") {
                // base 의 Core.loom 과 대소문자만 다르다
                out.push_back({"core.loom", "script CoreLow { initial state Idle {} }\n"});
                return true;
            }
            return false;
        };
        auto fail = [&](std::string why) {
            reason = std::move(why);
            return false;
        };

        loom::ScriptRuntime rt;
        loom::AddStandardLibrary(rt.Host());
        loom::ScriptLoadReport rep;
        const std::vector<fs::path> mods{root / "mod1" / "Scripts", root / "mod2" / "Scripts", root / "mod3" / "Scripts"};
        if (!rt.LoadDirectoryWithReport("base", mods, rep, 60, +fakeRead, true)) {
            return fail("가짜 리더 격리 로드가 실패했다: " + rep.error);
        }
        if (rep.mods[0].loaded || !rep.mods[1].loaded || rep.mods[2].loaded) {
            return fail("mod1(컴파일)·mod3(대소문자)은 빠지고 mod2 는 로드되어야 한다: " + rep.error);
        }
        if (rep.mods[1].replacedFiles != std::vector<std::string>{"Core.loom"} || !rep.mods[1].error.empty()) {
            return fail("mod1 이 빠져도 mod2 의 바꾼 파일은 Core.loom 하나여야 한다(같은 층 쌍 extra.loom 은 넣지 않는다)");
        }
        if (rep.mods[2].error != "앞선 층의 파일과 대소문자만 다르다: core.loom (앞선 층: Core.loom)" ||
            rep.mods[0].error.find("Bad.loom") == std::string::npos) {
            return fail("빠진 모드마다 제 사유가 제 자리에 남아야 한다: " + rep.mods[0].error + " / " + rep.mods[2].error);
        }
        if (rt.Module()->FindScript("CoreMod") < 0 || rt.Module()->FindScript("ExtraA") < 0 || rt.Module()->FindScript("ExtraB") < 0) {
            return fail("mod2 의 바꾼 파일과 같은 층 대소문자 쌍이 모두 모듈에 들어가야 한다");
        }

        // 핫 리로드(isolateOnReload=false)에서 베이스 오류가 나면 anyModFailed 는 false 여야 한다
        gBreakBase = true;
        loom::ScriptLoadReport reloadRep;
        const std::vector<fs::path> cleanMods{root / "mod1" / "Scripts", root / "mod2" / "Scripts"};
        if (rt.LoadDirectoryWithReport("base", cleanMods, reloadRep, 60, +fakeRead, false)) {
            return fail("베이스 문법 오류 핫 리로드는 실패해야 한다");
        }
        if (reloadRep.anyModFailed) {
            return fail("베이스 오류로 실패한 핫 리로드에서는 anyModFailed 가 false 여야 한다");
        }
    }
    return true;
}

// 모드 로드 리포트 계약: 같은 층 대소문자 쌍의 정확 일치 바꾸기 기록, 성공한 로드의 error 에 붙는 격리 요약(경고 줄은 없다),
// 대소문자 오류의 첫 로드 격리·핫 리로드 실패·격리 핫 리로드, 실패한 로드 뒤에도 돌던 모듈의 LastLoadReport 유지,
// 실패한 핫 리로드의 anyModFailed 와 추가 컴파일 없음을 검증한다. 어긋난 기대를 모두 모아 한 번에 보인다
static bool TestModLoadReport(std::string& reason) {
    static bool gBrokenBase = false;
    gBrokenBase = false;
    const fs::path root = "mods";
    auto modPath = [&](std::string_view name) { return root / std::string(name) / "Scripts"; };
    auto fakeRead = [](const fs::path& dir, std::string_view, std::string_view, std::vector<loom::FolderFile>& out,
                       std::string&) -> bool {
        const std::string key = FakeModLayerKey(dir);
        if (key == "base") {
            // 대소문자 구분 FS 처럼 같은 층에 A.loom 과 a.loom 이 함께 있다
            out.push_back({"A.loom", "script Upper { initial state Idle {} }\n"});
            out.push_back({"Core.loom", gBrokenBase ? "script Core { ??? }\n" : "script Core { initial state Idle {} }\n"});
            out.push_back({"a.loom", "script Lower { initial state Idle {} }\n"});
            return true;
        }
        if (key == "pair") {
            out.push_back({"a.loom", "script LowerMod { initial state Idle {} }\n"});
            return true;
        }
        if (key == "casey") {
            out.push_back({"core.loom", "script CoreMod { initial state Idle {} }\n"});
            return true;
        }
        if (key == "good") {
            out.push_back({"Good.loom", "script GoodMod { initial state Idle {} }\n"});
            return true;
        }
        if (key == "bad1") {
            out.push_back({"Bad1.loom", "script Bad1 { ??? }\n"});
            return true;
        }
        if (key == "bad2") {
            out.push_back({"Bad2.loom", "script Bad2 { ??? }\n"});
            return true;
        }
        return false;
    };
    auto has = [](const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; };
    auto expect = [&reason](bool ok, std::string_view why) {
        if (!ok) {
            reason += reason.empty() ? "" : " / ";
            reason += why;
        }
    };
    auto finish = [&] { return reason.empty(); };
    const std::string caseMessage = "앞선 층의 파일과 대소문자만 다르다: core.loom (앞선 층: Core.loom)";

    // 1) 뒤 층 a.loom 은 같은 층 쌍 가운데 정확히 같은 a.loom 을 바꾸고, 바꾼 파일 기록도 a.loom 이며 error 는 없다
    loom::ScriptRuntime rt;
    loom::AddStandardLibrary(rt.Host());
    loom::ScriptLoadReport rep;
    const std::vector<fs::path> pairMods{modPath("pair")};
    if (!rt.LoadDirectoryWithReport("base", pairMods, rep, 60, +fakeRead, false)) {
        reason = "같은 층 대소문자 쌍 위에 모드를 얹은 읽기가 실패했다: " + rep.error;
        return finish();
    }
    const loom::Module* pairModule = rt.Module();
    expect(pairModule->FindScript("Upper") >= 0 && pairModule->FindScript("LowerMod") >= 0 &&
               pairModule->FindScript("Lower") < 0,
           "모드 a.loom 은 A.loom 이 아니라 a.loom 을 바꿔야 한다");
    expect(rep.mods[0].replacedFiles == std::vector<std::string>{"a.loom"} && rep.error.empty() && !rep.anyModFailed,
           "정확 일치 바꾸기는 replacedFiles 에 a.loom 으로 남고 error 가 없어야 한다: " + rep.error);

    // 3·4) 기존 모듈을 유지하는 핫 리로드 실패: LastLoadReport 는 돌던 모듈의 리포트로 남고, anyModFailed 는 거짓이며 추가 컴파일이 없다
    int checkCalls = 0;
    rt.SetModuleCheck([&checkCalls](const loom::Module&) -> std::optional<std::string> {
        checkCalls++;
        return std::nullopt;
    });
    const std::vector<fs::path> pairBadMods{modPath("pair"), modPath("bad1")};
    loom::ScriptLoadReport failRep;
    if (rt.LoadDirectoryWithReport("base", pairBadMods, failRep, 60, +fakeRead, false) || rt.Module() != pairModule) {
        reason = "깨진 모드를 얹은 핫 리로드는 실패하고 돌던 모듈을 그대로 둬야 한다";
        return finish();
    }
    expect(!failRep.ok && !failRep.anyModFailed && has(failRep.error, "bad1/Scripts/Bad1.loom"),
           "실패한 핫 리로드 리포트는 ok·anyModFailed 가 거짓이고 error 에 모드 파일 오류가 있어야 한다: " + failRep.error);
    expect(checkCalls == 0, "실패한 핫 리로드가 베이스만으로 한 번 더 컴파일하면 안 된다(ModuleCheck 호출 " +
                                std::to_string(checkCalls) + "회)");

    // 대소문자 오류도 격리하지 않는 핫 리로드에서는 컴파일 없이 실패하고 원인 모드와 사유를 알린다
    const std::vector<fs::path> pairCaseMods{modPath("pair"), modPath("casey")};
    loom::ScriptLoadReport caseFailRep;
    const bool caseReloaded = rt.LoadDirectoryWithReport("base", pairCaseMods, caseFailRep, 60, +fakeRead, false);
    expect(!caseReloaded && rt.Module() == pairModule && !caseFailRep.ok && !caseFailRep.anyModFailed &&
               has(caseFailRep.error, "모드 2(") && has(caseFailRep.error, "casey/Scripts): " + caseMessage) &&
               caseFailRep.mods[1].error == caseMessage && caseFailRep.mods[0].error.empty() && checkCalls == 0,
           "대소문자 오류의 핫 리로드는 컴파일 없이 실패하고 error·mods[i].error 에 원인을 담아야 한다: " + caseFailRep.error);
    rt.SetModuleCheck({});
    const loom::ScriptLoadReport& last = rt.LastLoadReport();
    expect(last.ok && last.mods.size() == 1 && last.mods[0].loaded &&
               last.mods[0].replacedFiles == std::vector<std::string>{"a.loom"},
           "실패한 핫 리로드 뒤 LastLoadReport 는 돌던 모듈을 만든 로드의 리포트로 남아야 한다");

    // 격리 핫 리로드는 대소문자 오류가 난 모드만 빼고 모듈을 바꾼다
    loom::ScriptLoadReport isoReloadRep;
    expect(rt.LoadDirectoryWithReport("base", pairCaseMods, isoReloadRep, 60, +fakeRead, true) && rt.Module() != pairModule &&
               isoReloadRep.anyModFailed && isoReloadRep.mods[0].loaded && !isoReloadRep.mods[1].loaded &&
               has(isoReloadRep.error, "일부 모드를 빼고 읽었다: 모드 2("),
           "격리 핫 리로드는 대소문자 오류 모드만 빼야 한다: " + isoReloadRep.error);
    const loom::Module* isoModule = rt.Module();
    gBrokenBase = true;
    loom::ScriptLoadReport baseFailRep;
    const bool baseReloaded = rt.LoadDirectoryWithReport("base", pairMods, baseFailRep, 60, +fakeRead, true);
    gBrokenBase = false;
    expect(!baseReloaded && rt.Module() == isoModule && rt.LastLoadReport().ok && rt.LastLoadReport().mods.size() == 2 &&
               !baseFailRep.ok && !baseFailRep.anyModFailed,
           "격리 핫 리로드의 베이스 실패도 돌던 모듈과 LastLoadReport 를 그대로 둬야 한다");
    std::string srcErr;
    expect(rt.LoadSource("script Solo { initial state Idle {} }\n", srcErr) && rt.LastLoadReport().ok &&
               rt.LastLoadReport().mods.empty(),
           "디렉터리가 아닌 로드로 모듈을 바꾸면 LastLoadReport 는 모드 없는 성공 리포트여야 한다: " + srcErr);

    // 첫 로드 실패는 모듈이 없으므로 LastLoadReport 를 그 실패로 갱신한다
    gBrokenBase = true;
    loom::ScriptRuntime broken;
    loom::AddStandardLibrary(broken.Host());
    loom::ScriptLoadReport brokenRep;
    const bool brokenLoaded = broken.LoadDirectoryWithReport("base", pairMods, brokenRep, 60, +fakeRead, false);
    gBrokenBase = false;
    expect(!brokenLoaded && !broken.LastLoadReport().ok && !broken.LastLoadReport().error.empty() &&
               !brokenRep.anyModFailed,
           "모듈이 없는 첫 로드 실패는 LastLoadReport 를 그 실패 리포트로 바꿔야 한다");

    // 2) 첫 로드의 대소문자 오류 모드는 빠지고, 그 사유가 LoadDirectory 의 error 와 report.error 에 모드 번호·폴더·경로로 나온다
    loom::ScriptRuntime cased;
    loom::AddStandardLibrary(cased.Host());
    std::string err;
    const std::vector<fs::path> caseMods{modPath("casey")};
    expect(cased.LoadDirectory("base", err, 60, +fakeRead, caseMods) && has(err, "모드를 빼고 읽었다: 모드 1(") &&
               has(err, "casey/Scripts): " + caseMessage) && !has(err, "경고") && cased.LastLoadReport().error == err &&
               cased.LastLoadReport().anyModFailed && !cased.LastLoadReport().mods[0].loaded &&
               cased.Module()->FindScript("CoreMod") < 0 && cased.Module()->FindScript("Core") >= 0,
           "대소문자만 다른 모드 파일은 오류로 그 모드를 빼야 한다: " + err);

    // 5) 격리 로드에서 여러 모드가 빠지면 error 에 모드마다 폴더와 오류가 들어간다
    loom::ScriptRuntime isolated;
    loom::AddStandardLibrary(isolated.Host());
    const std::vector<fs::path> manyMods{modPath("bad1"), modPath("casey"), modPath("bad2"), modPath("good")};
    loom::ScriptLoadReport isoRep;
    if (!isolated.LoadDirectoryWithReport("base", manyMods, isoRep, 60, +fakeRead, true)) {
        reason = "모드 셋이 빠지는 격리 로드가 실패했다: " + isoRep.error;
        return finish();
    }
    expect(isoRep.anyModFailed && !isoRep.mods[0].loaded && !isoRep.mods[1].loaded && !isoRep.mods[2].loaded &&
               isoRep.mods[3].loaded,
           "bad1·casey·bad2 만 빠지고 good 은 로드되어야 한다");
    expect(has(isoRep.error, "일부 모드를 빼고") && has(isoRep.error, "모드 1(") && has(isoRep.error, "Bad1.loom") &&
               has(isoRep.error, "모드 3(") && has(isoRep.error, "Bad2.loom") && has(isoRep.error, "모드 2(") &&
               has(isoRep.error, caseMessage) && !has(isoRep.error, "모드 4("),
           "빠진 모드마다 폴더와 오류가 error 에 나와야 한다: " + isoRep.error);
    expect(has(isoRep.mods[0].error, "Bad1.loom") && !has(isoRep.mods[0].error, "Bad2.loom") &&
               has(isoRep.mods[2].error, "Bad2.loom") && !has(isoRep.mods[2].error, "모드 3(") &&
               isoRep.mods[1].error == caseMessage,
           "report.mods[i].error 는 그 모드의 오류만 담아야 한다");

    // 6) 사유를 비운 채 false 를 돌려준 리더의 모드도 읽기 실패로 빠지고 사유가 채워진다
    loom::ScriptRuntime silent;
    loom::AddStandardLibrary(silent.Host());
    const std::vector<fs::path> silentMods{modPath("silent"), modPath("good")};
    loom::ScriptLoadReport silentRep;
    expect(silent.LoadDirectoryWithReport("base", silentMods, silentRep, 60, +fakeRead, false) && silentRep.anyModFailed &&
               !silentRep.mods[0].loaded && has(silentRep.mods[0].error, "읽지 못했다") && silentRep.mods[1].loaded,
           "사유 없이 실패한 모드 폴더는 빠지고 사유가 있어야 한다: " + silentRep.error);
    return finish();
}

}  // namespace

void RunCoreRuntimeTests(int& passed, int& failed) {
    RunTest("Api/object_handles", TestObjectHandlesApi, passed, failed);
    RunTest("Api/nested_despawn", TestNestedDespawn, passed, failed);
    RunTest("Scheduler/update_scratch_reuse", TestSchedulerScratchReuse, passed, failed);
    RunTest("Api/spawn_script_fields", TestSpawnScriptFields, passed, failed);
    RunTest("Vm/unbalanced_unwatch_undefer", TestUnbalancedUnwatchUndefer, passed, failed);
    RunTest("Api/field_access", TestFieldAccess, passed, failed);
    RunTest("Api/bind_wait", TestBindWait, passed, failed);
    RunTest("Api/bytecode_header", TestBytecodeHeader, passed, failed);
    RunTest("Api/framework_runtime", TestFrameworkRuntime, passed, failed);
    RunTest("Core/host_manifest", TestCoreHostManifest, passed, failed);
    RunTest("Core/host_manifest_enum_types", TestHostManifestEnumTypes, passed, failed);
    RunTest("Core/trace_and_inspector", TestCoreTraceAndInspector, passed, failed);
    RunTest("Core/inspector_private_name", TestInspectorPrivateName, passed, failed);
    RunTest("Core/private_script_display_name", TestPrivateScriptDisplayName, passed, failed);
    RunTest("Core/private_script_members", TestPrivateScriptMembers, passed, failed);
    RunTest("Core/tick_stats", TestCoreTickStats, passed, failed);
    RunTest("Api/runtime_tools", TestRuntimeTools, passed, failed);
    RunTest("Api/read_folder_files", TestReadFolderFiles, passed, failed);
    RunTest("Api/load_directory_mods", TestLoadDirectoryMods, passed, failed);
    RunTest("Api/namespace_and_private", TestNamespaceAndPrivate, passed, failed);
    RunTest("Api/duplicate_origin_diag", TestDuplicateOriginDiag, passed, failed);
    RunTest("Api/overlay_by_name", TestOverlayByName, passed, failed);
    RunTest("Api/check_mod_overlay", TestCheckModOverlay, passed, failed);
    RunTest("Api/mod_overlay_runtime", TestModOverlayRuntime, passed, failed);
    RunTest("Api/load_directory_isolation", TestLoadDirectoryIsolation, passed, failed);
    RunTest("Api/mod_edge_cases", TestModEdgeCases, passed, failed);
    RunTest("Api/mod_load_report", TestModLoadReport, passed, failed);
    RunTest("Api/runtime_error_sink", TestRuntimeErrorSink, passed, failed);
    RunTest("Scheduler/flush_inside_tick", TestFlushEventsInsideTick, passed, failed);
}
