// 언어 서버(Source/Lsp) 테스트. 분석 계층(Project)의 정의 찾기·hover·완성·인자 도움말·참조·이름 바꾸기·개요·시맨틱 토큰과,
// 프로토콜 계층(RunServer)을 stringstream 으로 돌린 JSON-RPC 왕복(매니페스트 프로젝트, 호스트 등록 자리로 가기, 진단)을 확인한다

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Loom/Debug.h"
#include "Loom/Host.h"
#include "Loom/Json.h"
#include "Loom/RuntimeTools.h"
#include "Loom/StdLib.h"
#include "Lsp/Analysis.h"
#include "Lsp/Server.h"
#include "TestSupport.h"

namespace {

using loom::lsp::CompletionItem;
using loom::lsp::Position;
using loom::lsp::Project;
using loom::lsp::Symbol;
using loom::lsp::SymbolKind;

constexpr std::string_view kWalker = R"(// 방향
enum Dir { Left, Right = 5 }

record Wave { string enemy; int count; }

const Wave[] WAVES = { { "Slime", 3 }, { enemy = "Bat", count = 2 } };

// 두 값을 더한다
int Add(int a, int b)
{
    return a + b;
}

script Walker
{
    public int hp = 3;
    public vec2 aim = vec2(1.0, 0.0);
    public signal Ready;

    public void Hurt(int amount)
    {
        hp -= amount;
        int left = hp;
        print(left);
    }

    initial state Idle
    {
        enter
        {
            emit Ready;
            var total = Add(hp, Dir.Right);
            Hurt(total);
            go Run;
        }
    }

    state Run
    {
        on Kicked
        {
            float m = Mix(1.0, 2.0);
            print(aim.x + m);
            print(WAVES[0].count + WAVES.Length);
        }
    }
}
)";

constexpr std::string_view kRunner = R"(script Runner : Walker
{
    update
    {
        hp = Add(hp, 1);
    }
}
)";

// 테스트 호스트에 인자 이름이 붙은 함수 둘을 더한다
loom::Host MakeLspHost(loom::FakeWorld& world) {
    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::AddTestFunctions(host, nullptr, nullptr, &world);
    host.Bind("Mix(a, b)", [](double a, double b) { return a + b; });
    host.ObjectBind("Poke(power)", [](loom::ObjectHandle, int64_t) {});
    return host;
}

// walker 의 needle 을 바꾼 사본(완성·인자 도움말은 쓰다 만 코드에서 묻는다)
std::string Edited(std::string_view needle, std::string_view replacement) {
    std::string text(kWalker);
    size_t at = text.find(needle);
    return at == std::string::npos ? text : text.replace(at, needle.size(), replacement);
}

struct Fixture {
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    Project project;

    explicit Fixture(std::string walker = std::string(kWalker)) {
        project.Build({{"a.loom", std::move(walker)}, {"b.loom", std::string(kRunner)}}, host);
    }

    // file 에서 needle 의 nth 번째가 시작하는 자리에 offset 바이트를 더한 자리
    Position At(int file, std::string_view needle, int nth = 0, int offset = 0) const {
        const std::string& text = project.File(file).text;
        size_t at = std::string::npos;
        for (int i = 0; i <= nth; i++) {
            at = text.find(needle, at == std::string::npos ? 0 : at + 1);
        }
        return at == std::string::npos ? Position{} : project.PositionOf(file, at + static_cast<size_t>(offset));
    }

    // needle 자리의 이름이 가리키는 선언이 declNeedle 자리(같은 파일 또는 declFile)에 있는가
    bool Resolves(int file, std::string_view needle, int nth, int declFile, std::string_view declNeedle, int declOffset,
                  SymbolKind kind, std::string& reason) const {
        int id = project.SymbolAt(file, At(file, needle, nth, 1));
        if (id < 0) {
            reason = "선언을 못 찾았다: " + std::string(needle);
            return false;
        }
        const Symbol& s = project.Sym(id);
        Position expected = At(declFile, declNeedle, 0, declOffset);
        if (s.kind != kind || s.file != declFile || s.pos != expected) {
            reason = "선언 자리가 다르다: " + std::string(needle) + " → " + s.name;
            return false;
        }
        return true;
    }

    std::vector<std::string> Labels(int file, Position pos) const {
        std::vector<std::string> labels;
        for (const CompletionItem& item : project.Complete(file, pos)) {
            labels.push_back(item.label);
        }
        return labels;
    }
};

bool Has(const std::vector<std::string>& list, std::string_view name) {
    return std::find(list.begin(), list.end(), name) != list.end();
}

bool Expect(bool condition, std::string& reason, std::string_view what) {
    if (!condition) {
        reason = std::string(what);
    }
    return condition;
}

bool RunLspDefinitionTest(std::string& reason) {
    Fixture fx;
    if (!Expect(fx.project.Compile().empty(), reason, "픽스처가 컴파일되어야 한다")) {
        return false;
    }
    return fx.Resolves(0, "Add(hp", 0, 0, "Add(int", 0, SymbolKind::Function, reason) &&
           fx.Resolves(0, "hp -=", 0, 0, "hp = 3", 0, SymbolKind::Field, reason) &&
           fx.Resolves(0, "amount;", 0, 0, "amount)", 0, SymbolKind::Param, reason) &&
           fx.Resolves(0, "left);", 0, 0, "left = hp", 0, SymbolKind::Local, reason) &&
           fx.Resolves(0, "Right);", 0, 0, "Right = 5", 0, SymbolKind::EnumMember, reason) &&
           fx.Resolves(0, "Dir.Right", 0, 0, "Dir {", 0, SymbolKind::Enum, reason) &&
           fx.Resolves(0, "Run;", 0, 0, "Run\n", 0, SymbolKind::State, reason) &&
           fx.Resolves(0, "Ready;", 1, 0, "Ready;", 0, SymbolKind::Signal, reason) &&
           fx.Resolves(0, "count + WAVES", 0, 0, "count; }", 0, SymbolKind::RecordField, reason) &&
           fx.Resolves(0, "Hurt(total", 0, 0, "Hurt(int", 0, SymbolKind::Method, reason) &&
           // 조상 스크립트의 필드와 다른 파일의 전역 함수
           fx.Resolves(1, "hp = Add", 0, 0, "hp = 3", 0, SymbolKind::Field, reason) &&
           fx.Resolves(1, "Add(hp", 0, 0, "Add(int", 0, SymbolKind::Function, reason) &&
           fx.Resolves(1, "Walker", 0, 0, "Walker\n", 0, SymbolKind::Script, reason);
}

bool RunLspHoverTest(std::string& reason) {
    Fixture fx;
    auto hover = [&](int file, std::string_view needle, int nth = 0) {
        std::optional<loom::lsp::HoverResult> h = fx.project.Hover(file, fx.At(file, needle, nth, 1));
        return h ? h->markdown : std::string();
    };
    std::string mix = hover(0, "Mix(");
    std::string add = hover(0, "Add(hp");
    std::string aim = hover(0, "aim.x");
    std::string x = hover(0, "x + m", 0);
    std::string state = hover(0, "Run", 0);
    return Expect(mix.find("float Mix(float a, float b)") != std::string::npos, reason, "호스트 함수 hover 에 인자 이름: " + mix) &&
           Expect(add.find("int Add(int a, int b)") != std::string::npos && add.find("두 값을 더한다") != std::string::npos,
                  reason, "스크립트 함수 hover 에 선언과 위 주석: " + add) &&
           Expect(aim.find("vec2 aim") != std::string::npos, reason, "필드 hover: " + aim) &&
           Expect(x.find("float vec2.x") != std::string::npos, reason, "vec2 멤버 hover: " + x) &&
           Expect(state.find("state Run") != std::string::npos, reason, "go 대상 상태 hover: " + state);
}

bool RunLspCompletionMembersTest(std::string& reason) {
    Fixture vec(Edited("print(left);", "aim."));
    std::vector<std::string> vecItems = vec.Labels(0, vec.At(0, "aim.", 0, 4));
    Fixture enm(Edited("print(left);", "Dir."));
    std::vector<std::string> enumItems = enm.Labels(0, enm.At(0, "Dir.", 0, 4));
    Fixture rec(Edited("print(left);", "WAVES[1]."));
    std::vector<std::string> recordItems = rec.Labels(0, rec.At(0, "WAVES[1].", 0, 9));
    Fixture obj(Edited("print(left);", "object o = nil; o."));
    std::vector<std::string> objectItems = obj.Labels(0, obj.At(0, "o.", 0, 2));
    return Expect(Has(vecItems, "x") && Has(vecItems, "y") && !Has(vecItems, "z") && !Has(vecItems, "hp"), reason, "vec2 멤버") &&
           Expect(Has(enumItems, "Left") && Has(enumItems, "Right") && enumItems.size() == 2, reason, "enum 멤버") &&
           Expect(Has(recordItems, "enemy") && Has(recordItems, "count") && recordItems.size() == 2, reason, "record 필드") &&
           Expect(Has(objectItems, "Poke") && !Has(objectItems, "Mix"), reason, "object 멤버");
}

bool RunLspCompletionContextTest(std::string& reason) {
    Fixture go(Edited("go Run;", "go "));
    std::vector<std::string> states = go.Labels(0, go.At(0, "go ", 0, 3));
    Fixture emit(Edited("emit Ready;", "emit "));
    std::vector<std::string> signals = emit.Labels(0, emit.At(0, "emit ", 0, 5));
    Fixture fx;
    // Hurt 몸통 안: 인자·지역·필드·전역·호스트가 보인다. Idle 의 enter 에서는 Hurt 의 지역이 안 보인다
    std::vector<std::string> inHurt = fx.Labels(0, fx.At(0, "print(left)", 0, 0));
    std::vector<std::string> inEnter = fx.Labels(0, fx.At(0, "Hurt(total)", 0, 0));
    return Expect(Has(states, "Idle") && Has(states, "Run") && states.size() == 2, reason, "go 뒤에는 상태만") &&
           Expect(Has(signals, "Ready") && signals.size() == 1, reason, "emit 뒤에는 시그널만") &&
           Expect(Has(inHurt, "amount") && Has(inHurt, "left") && Has(inHurt, "hp") && Has(inHurt, "Add") && Has(inHurt, "Mix") &&
                      Has(inHurt, "Seconds"),
                  reason, "함수 몸통의 이름들") &&
           Expect(Has(inEnter, "total") && !Has(inEnter, "left") && !Has(inEnter, "amount"), reason, "다른 몸통의 지역은 안 보인다");
}

// 표 참조(int[]·Wave[] 인자·지역)의 타입, 첨자·.Length 멤버, ignore 뒤에 오는 이벤트
bool RunLspTableRefTest(std::string& reason) {
    const std::string table = "int First(int[] offs, Wave[] waves)\n{\n    Wave[] local = waves;\n    return offs[0] + local[0].count + offs.Length;\n}\n\n// 두 값을 더한다";
    Fixture fx(Edited("// 두 값을 더한다", table));
    if (!Expect(fx.project.Compile().empty(), reason, "표 참조 픽스처가 컴파일되어야 한다")) {
        return false;
    }
    auto hover = [&](std::string_view needle, int nth = 0) {
        std::optional<loom::lsp::HoverResult> h = fx.project.Hover(0, fx.At(0, needle, nth, 1));
        return h ? h->markdown : std::string();
    };
    std::string offs = hover("offs[0]");
    std::string first = hover("First(");
    std::string count = hover("count + offs");
    Fixture len(Edited("// 두 값을 더한다", "int Len(int[] offs) { return offs.; }\n// 두 값을 더한다"));
    std::vector<std::string> lenItems = len.Labels(0, len.At(0, "offs.;", 0, 5));
    Fixture row(Edited("// 두 값을 더한다", "int Row(Wave[] waves) { return waves[0].; }\n// 두 값을 더한다"));
    std::vector<std::string> rowItems = row.Labels(0, row.At(0, "waves[0].;", 0, 9));
    // 스크립트 바로 아래의 on 만 ignore 로 막을 수 있다. 상태 Run 의 on Kicked 는 후보가 아니다
    Fixture ign(Edited("    state Run\n", "    on Poked\n    {\n    }\n\n    state Rest\n    {\n        ignore \n    }\n\n    state Run\n"));
    std::vector<std::string> ignoreItems = ign.Labels(0, ign.At(0, "ignore ", 0, 7));
    return Expect(offs.find("int[] offs") != std::string::npos, reason, "표 인자 hover: " + offs) &&
           Expect(first.find("int First(int[] offs, Wave[] waves)") != std::string::npos, reason, "표 인자 함수 hover: " + first) &&
           Expect(count.find("count") != std::string::npos, reason, "레코드 표 요소의 필드 hover: " + count) &&
           Expect(lenItems.size() == 1 && Has(lenItems, "Length"), reason, "표 참조 멤버는 Length 뿐이다") &&
           Expect(Has(rowItems, "enemy") && Has(rowItems, "count") && rowItems.size() == 2, reason, "레코드 표 요소의 필드") &&
           Expect(Has(ignoreItems, "Poked") && !Has(ignoreItems, "Kicked"), reason, "ignore 뒤에는 스크립트 바로 아래 on 의 이벤트만");
}

bool RunLspSignatureTest(std::string& reason) {
    Fixture fx(Edited("Mix(1.0, 2.0);", "Mix(1.0, "));
    std::optional<loom::lsp::SignatureResult> sig = fx.project.Signature(0, fx.At(0, "Mix(1.0, ", 0, 9));
    if (!Expect(sig.has_value(), reason, "인자 도움말이 없다")) {
        return false;
    }
    auto param = [&](size_t i) {
        return i < sig->params.size() ? sig->label.substr(sig->params[i].first, sig->params[i].second - sig->params[i].first)
                                      : std::string();
    };
    Fixture first(Edited("Mix(1.0, 2.0);", "Mix("));
    std::optional<loom::lsp::SignatureResult> sig0 = first.project.Signature(0, first.At(0, "Mix(", 0, 4));
    return Expect(sig->label == "float Mix(float a, float b)", reason, "라벨: " + sig->label) &&
           Expect(param(0) == "float a" && param(1) == "float b", reason, "인자 범위") &&
           Expect(sig->activeParameter == 1, reason, "쉼표 하나 뒤는 둘째 인자") &&
           Expect(sig0 && sig0->activeParameter == 0, reason, "여는 괄호 뒤는 첫 인자");
}

bool RunLspReferencesRenameTest(std::string& reason) {
    Fixture fx;
    int hp = fx.project.SymbolAt(0, fx.At(0, "hp = 3", 0, 1));
    std::vector<loom::lsp::SymbolLocation> refs = fx.project.References(hp, true);
    std::vector<loom::lsp::SymbolLocation> uses = fx.project.References(hp, false);
    int inRunner = static_cast<int>(std::count_if(refs.begin(), refs.end(), [](const auto& r) { return r.file == 1; }));
    int mix = fx.project.SymbolAt(0, fx.At(0, "Mix(", 0, 1));
    int print = fx.project.SymbolAt(0, fx.At(0, "print(", 0, 1));
    // a.loom: 선언, hp -=, = hp, Add(hp / b.loom: hp =, Add(hp
    return Expect(refs.size() == 6 && uses.size() == 5 && inRunner == 2, reason, "필드 참조 수") &&
           Expect(fx.project.CanRename(hp), reason, "필드는 바꿀 수 있다") &&
           Expect(!fx.project.CanRename(mix) && !fx.project.CanRename(print), reason, "호스트 함수는 바꿀 수 없다");
}

bool RunLspOutlineSemanticTest(std::string& reason) {
    Fixture fx;
    std::vector<std::string> top;
    std::vector<std::string> walker;
    for (const loom::lsp::OutlineItem& item : fx.project.Outline(0)) {
        top.push_back(item.name);
        if (item.name == "Walker") {
            for (const loom::lsp::OutlineItem& child : item.children) {
                walker.push_back(child.name);
            }
        }
    }
    if (!Expect(top == std::vector<std::string>{"Dir", "Wave", "WAVES", "Add", "Walker"}, reason, "맨 바깥 개요") ||
        !Expect(Has(walker, "hp") && Has(walker, "aim") && Has(walker, "Ready") && Has(walker, "Hurt") && Has(walker, "Idle") &&
                    Has(walker, "Run"),
                reason, "스크립트 개요")) {
        return false;
    }
    std::vector<loom::lsp::SemanticToken> tokens = fx.project.SemanticTokens(0);
    auto tokenAt = [&](Position pos) -> const loom::lsp::SemanticToken* {
        for (const loom::lsp::SemanticToken& t : tokens) {
            if (t.pos == pos) {
                return &t;
            }
        }
        return nullptr;
    };
    const loom::lsp::SemanticToken* mix = tokenAt(fx.At(0, "Mix("));
    const loom::lsp::SemanticToken* hpDecl = tokenAt(fx.At(0, "hp = 3"));
    const loom::lsp::SemanticToken* right = tokenAt(fx.At(0, "Right);"));
    return Expect(mix && mix->type == loom::lsp::kSemFunction && (mix->modifiers & loom::lsp::kSemDefaultLibrary), reason,
                  "호스트 함수 토큰") &&
           Expect(hpDecl && hpDecl->type == loom::lsp::kSemProperty && (hpDecl->modifiers & loom::lsp::kSemDeclaration), reason,
                  "필드 선언 토큰") &&
           Expect(right && right->type == loom::lsp::kSemEnumMember && (right->modifiers & loom::lsp::kSemReadonly), reason,
                  "enum 멤버 토큰");
}

// ---- 프로토콜 계층 ----------------------------------------------------------------------------------------------

std::string Frame(const std::string& json) { return "Content-Length: " + std::to_string(json.size()) + "\r\n\r\n" + json; }

std::vector<loom::JsonValue> SplitMessages(const std::string& out) {
    std::vector<loom::JsonValue> messages;
    size_t at = 0;
    while (true) {
        size_t header = out.find("Content-Length: ", at);
        size_t body = out.find("\r\n\r\n", header);
        if (header == std::string::npos || body == std::string::npos) {
            break;
        }
        size_t length = std::stoul(out.substr(header + 16, body - header - 16));
        loom::JsonValue value;
        std::string error;
        if (loom::ParseJson(std::string_view(out).substr(body + 4, length), value, error)) {
            messages.push_back(std::move(value));
        }
        at = body + 4 + length;
    }
    return messages;
}

const loom::JsonValue* ResponseTo(const std::vector<loom::JsonValue>& messages, int id) {
    for (const loom::JsonValue& m : messages) {
        int64_t got = 0;
        if (const loom::JsonValue* v = m.Find("id"); v && v->GetInt64(got) && got == id) {
            return &m;
        }
    }
    return nullptr;
}

std::string Escape(std::string_view text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            default: out += c;
        }
    }
    return out;
}

// 응답을 "키=값" 줄로 펴서 찾을 문자열이 들어 있는지만 본다(멤버 순서대로)
void Flatten(const loom::JsonValue& v, std::string& out) {
    if (v.IsString()) {
        out += v.AsString() + '\n';
    } else if (v.IsArray()) {
        for (const loom::JsonValue& item : v.Items()) {
            Flatten(item, out);
        }
    } else if (v.IsObject()) {
        for (const auto& [key, item] : v.Members()) {
            out += key + "=";
            Flatten(item, out);
        }
    } else {
        out += '\n';
    }
}

std::string Uri(const fs::path& path) {
    std::u8string u8 = path.generic_u8string();
    std::string s(u8.begin(), u8.end());
    if (s.size() >= 2 && s[1] == ':') {
        s = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])))) + "%3A" + s.substr(2);
    }
    // POSIX 절대 경로는 이미 '/' 로 시작하므로 슬래시를 하나만 더 붙인다(file:///tmp/x)
    return (s.starts_with('/') ? "file://" : "file:///") + s;
}

std::string Request(int id, std::string_view method, const std::string& params) {
    return Frame("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"method\":\"" + std::string(method) +
                 "\",\"params\":" + params + "}");
}

std::string Notification(std::string_view method, const std::string& params) {
    return Frame("{\"jsonrpc\":\"2.0\",\"method\":\"" + std::string(method) + "\",\"params\":" + params + "}");
}

std::string PositionParams(const std::string& uri, int line, int character) {
    return "{\"textDocument\":{\"uri\":\"" + uri + "\"},\"position\":{\"line\":" + std::to_string(line) +
           ",\"character\":" + std::to_string(character) + "}}";
}

// 매니페스트가 붙은 임시 스크립트 폴더로 서버를 돌린다: 호스트 함수로 가기(C++ 등록 자리), hover 의 C++ 주석 설명,
// 열린 문서의 진단, 다른 파일까지 고치는 이름 바꾸기, shutdown → exit 의 종료 코드. 게임처럼 매니페스트 옆 Scripts/ 아래에 두고
// 한 파일은 하위 폴더(Scripts/Enemies)에 두어 하위 폴더까지 한 프로젝트로 묶는지도 본다
bool RunLspServerRoundTripTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts" / "Enemies", ec);
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    // 이 파일에서 등록한 함수의 source 를 매니페스트 폴더의 Host.cpp 로 바꿔 적는다(엔진 프로젝트의 상대 경로 source 와 같은 꼴)
    std::string manifest = host.ExportManifestJson();
    const std::string selfSource = "\"source\": \"" + Escape(std::source_location::current().file_name()) + "\"";
    for (size_t at = manifest.find(selfSource); at != std::string::npos; at = manifest.find(selfSource, at)) {
        manifest.replace(at, selfSource.size(), "\"source\": \"Host.cpp\"");
    }
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << manifest;
    std::ofstream(dir / "Host.cpp", std::ios::binary) << "void Register(Host& host) {\n"
                                                         "    // 두 수를 섞는다\n"
                                                         "    host.Bind(\"Mix(a, b)\", Mix);\n"
                                                         "}\n";
    std::ofstream(dir / "Scripts" / "Enemies" / "b.loom", std::ios::binary) << kRunner;
    std::string walker = Edited("float m = Mix(1.0, 2.0);", "float m = Mix(1.0, true);");  // 인자 타입 오류
    std::ofstream(dir / "Scripts" / "a.loom", std::ios::binary) << walker;

    std::string a = Uri(dir / "Scripts" / "a.loom");
    // 줄·칸(0 부터): "Mix(" 의 M, "hp = 3" 의 h
    auto lineCol = [&](std::string_view needle) {
        size_t at = walker.find(needle);
        size_t lineStart = walker.rfind('\n', at);
        lineStart = lineStart == std::string::npos ? 0 : lineStart + 1;
        return std::pair<int, int>(static_cast<int>(std::count(walker.begin(), walker.begin() + static_cast<long long>(at), '\n')),
                                   static_cast<int>(at - lineStart));
    };
    auto [mixLine, mixCol] = lineCol("Mix(1.0");
    auto [hpLine, hpCol] = lineCol("hp = 3");

    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + a +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(walker) + "\"}}");
    in += Request(2, "textDocument/hover", PositionParams(a, mixLine, mixCol + 1));
    in += Request(3, "textDocument/definition", PositionParams(a, mixLine, mixCol + 1));
    in += Request(4, "textDocument/rename",
                  PositionParams(a, hpLine, hpCol).insert(1, "\"newName\":\"health\","));
    in += Request(5, "textDocument/completion", PositionParams(a, mixLine, mixCol));
    in += Request(6, "textDocument/unknownThing", "{}");
    in += Request(7, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    int code = loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    auto text = [](const loom::JsonValue* m) {
        std::string flat;
        if (m) {
            Flatten(*m, flat);
        }
        return flat;
    };
    std::string hover = text(ResponseTo(messages, 2));
    std::string definition = text(ResponseTo(messages, 3));
    std::string rename = text(ResponseTo(messages, 4));
    std::string completion = text(ResponseTo(messages, 5));
    const loom::JsonValue* unknown = ResponseTo(messages, 6);
    std::string diagnostics;
    for (const loom::JsonValue& m : messages) {
        if (const loom::JsonValue* method = m.Find("method"); method && method->AsString() == "textDocument/publishDiagnostics") {
            diagnostics += text(&m);
        }
    }
    return Expect(code == 0, reason, "shutdown 뒤 exit 는 0") &&
           Expect(hover.find("float Mix(float a, float b)") != std::string::npos && hover.find("두 수를 섞는다") != std::string::npos,
                  reason, "hover: 인자 이름과 C++ 주석 설명: " + hover) &&
           Expect(definition.find("Host.cpp") != std::string::npos, reason, "호스트 함수 정의는 C++ 등록 자리: " + definition) &&
           Expect(rename.find("a.loom") != std::string::npos && rename.find("Enemies/b.loom") != std::string::npos &&
                      rename.find("health") != std::string::npos,
                  reason, "이름 바꾸기는 하위 폴더 파일까지 두 파일을 고친다: " + rename) &&
           Expect(completion.find("label=Mix") != std::string::npos, reason, "완성 목록") &&
           Expect(unknown && unknown->Find("error"), reason, "모르는 요청은 오류로 답한다") &&
           Expect(diagnostics.find("a.loom") != std::string::npos && diagnostics.find("message=") != std::string::npos, reason,
                  "인자 타입 오류의 진단: " + diagnostics);
}

// 모드 폴더(<매니페스트 폴더>/Mods/<모드>/Scripts)의 파일은 기본 Scripts 위에 그 모드를 얹은 프로젝트로 묶는다: 바꾼 파일과 모드에만 있는
// 파일 모두 기본 파일의 상수로 가고, 같은 상대 경로의 기본 파일은 모드 파일로 바뀌어 스크립트 이름이 겹치지 않고, 진단은 모드 폴더 파일에만 보낸다
bool RunLspModProjectTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_mod_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const fs::path mod = dir / "Mods" / "More" / "Scripts";
    fs::create_directories(dir / "Scripts", ec);
    fs::create_directories(mod / "Enemies", ec);
    loom::FakeWorld world;
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << MakeLspHost(world).ExportManifestJson();
    auto script = [](std::string_view name, std::string_view field) {
        return "script " + std::string(name) + "\n{\n    " + std::string(field) + "\n\n    initial state Idle\n    {\n    }\n}\n";
    };
    std::ofstream(dir / "Scripts" / "consts.loom", std::ios::binary) << "const int SPEED = 3;\n";
    std::ofstream(dir / "Scripts" / "enemy.loom", std::ios::binary) << script("Enemy", "int hp = 1;");
    const std::string enemy = script("Enemy", "int hp = SPEED;");
    std::ofstream(mod / "enemy.loom", std::ios::binary) << enemy;
    std::ofstream(mod / "Enemies" / "bat.loom", std::ios::binary) << script("Bat", "int hp = SPEED + true;");  // 타입 오류
    const std::string tune = "const int FAST = SPEED * 2;\n";
    std::ofstream(mod / "tune.loom", std::ios::binary) << tune;

    const std::string uri = Uri(mod / "enemy.loom");
    const size_t at = enemy.find("SPEED");
    const int line = static_cast<int>(std::count(enemy.begin(), enemy.begin() + static_cast<long long>(at), '\n'));
    const int col = static_cast<int>(at - enemy.rfind('\n', at) - 1);
    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + uri +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(enemy) + "\"}}");
    in += Request(2, "textDocument/definition", PositionParams(uri, line, col + 1));
    in += Request(4, "textDocument/definition",
                  PositionParams(Uri(mod / "tune.loom"), 0, static_cast<int>(tune.find("SPEED")) + 1));
    in += Request(3, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    std::string definition;
    if (const loom::JsonValue* m = ResponseTo(messages, 2)) {
        Flatten(*m, definition);
    }
    std::string tuneDefinition;
    if (const loom::JsonValue* m = ResponseTo(messages, 4)) {
        Flatten(*m, tuneDefinition);
    }
    // URI 꼬리 → 그 URI 로 마지막에 보낸 진단 수
    std::map<std::string, size_t> published;
    for (const loom::JsonValue& m : messages) {
        const loom::JsonValue* method = m.Find("method");
        const loom::JsonValue* params = m.Find("params");
        if (!method || method->AsString() != "textDocument/publishDiagnostics" || !params) {
            continue;
        }
        const std::string& u = params->Find("uri")->AsString();
        const size_t mods = u.find("/Mods/");
        const size_t scripts = u.find("/Scripts/");
        published[mods != std::string::npos ? u.substr(mods) : scripts != std::string::npos ? u.substr(scripts) : u] =
            params->Find("diagnostics")->Items().size();
    }
    auto count = [&](const std::string& tail) {
        auto it = published.find(tail);
        return it == published.end() ? std::string("없음") : std::to_string(it->second);
    };
    return Expect(definition.find("/Scripts/consts.loom") != std::string::npos && definition.find("Mods") == std::string::npos,
                  reason, "모드 파일의 SPEED 는 기본 폴더의 consts.loom 으로 간다: " + definition) &&
           Expect(tuneDefinition.find("/Scripts/consts.loom") != std::string::npos &&
                      tuneDefinition.find("Mods") == std::string::npos,
                  reason, "모드에만 있는 파일의 SPEED 도 기본 폴더의 consts.loom 으로 간다: " + tuneDefinition) &&
           Expect(count("/Mods/More/Scripts/tune.loom") == "0", reason,
                  "모드에만 있는 오류 없는 파일은 진단이 없다: " + count("/Mods/More/Scripts/tune.loom")) &&
           Expect(count("/Mods/More/Scripts/enemy.loom") == "0", reason,
                  "기본 enemy.loom 을 바꾼 모드 파일은 이름이 겹치지 않아 진단이 없다: " + count("/Mods/More/Scripts/enemy.loom")) &&
           Expect(count("/Mods/More/Scripts/Enemies/bat.loom") != "0" && count("/Mods/More/Scripts/Enemies/bat.loom") != "없음", reason,
                  "모드 하위 폴더 파일의 타입 오류를 보낸다") &&
           Expect(count("/Scripts/consts.loom") == "없음" && count("/Scripts/enemy.loom") == "없음", reason,
                  "모드 프로젝트는 기본 폴더 파일의 진단을 보내지 않는다");
}

// 기본 폴더 파일의 선언을 바꾸면 같은 매니페스트의 모드 폴더 파일(쓴 자리, 기본 파일을 같은 상대 경로로 통째로 바꾼 모드 파일)도
// 함께 바뀌어 기본과 모드마다의 묶음이 모두 오류 없이 컴파일된다. 모드 파일의 쓴 자리에서 바꿔도 같은 파일을 고치고, 참조 찾기도
// 모든 모드 폴더를 본다. 한 모드에만 있는 파일의 선언은 다른 모드의 같은 이름과 묶지 않는다. 모드에만 있는 자손 스크립트의 멤버에서
// 바꾸면 묶음이 기본 파일의 조상 멤버까지 바꾸므로 다른 모드의 자손 멤버와 모드가 바꾼 파일의 같은 자리도 함께 바꾼다
bool RunLspModRenameTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_mod_rename_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::map<std::string, std::string> files = {
        {"Scripts/common.loom", "int Boost(int x) { return x + 1; }\nscript Boss {\n    public int hp = 1;\n"
                                "    public void Ping(int n) { hp += n; }\n"
                                "    initial state Idle { enter { hp = Boost(hp); Ping(1); } }\n}\n"},
        {"Scripts/use.loom", "int Twice() { return Boost(2) * 2; }\n"},
        {"Mods/A/Scripts/a.loom", "int Own() { return Boost(4); }\nscript Sub : Boss {\n    override void Ping(int n) { hp = n; }\n}\n"},
        {"Mods/B/Scripts/b.loom", "int Own() { return 2; }\nint Thrice() { return Boost(3) * Own(); }\n"
                                  "script Sub2 : Boss {\n    override void Ping(int n) { hp = n * 2; }\n}\n"},
        {"Mods/C/Scripts/common.loom", "int Boost(int x) { return x; }\nscript Boss {\n    public int hp = 0;\n"
                                       "    public void Ping(int n) { hp -= n; }\n"
                                       "    initial state Idle { enter { hp = Boost(hp); Ping(2); } }\n}\n"},
    };
    loom::FakeWorld world;
    const loom::Host host = MakeLspHost(world);
    fs::create_directories(dir, ec);
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << host.ExportManifestJson();
    for (const auto& [rel, text] : files) {
        fs::create_directories((dir / rel).parent_path(), ec);
        std::ofstream(dir / rel, std::ios::binary) << text;
    }
    // 그 파일에서 needle 이 처음 나온 자리(0 부터 줄·칸)
    auto at = [&](const std::string& rel, std::string_view needle) {
        const std::string& text = files[rel];
        const size_t pos = text.find(needle);
        const size_t lineStart = text.rfind('\n', pos);
        return PositionParams(Uri(dir / rel), static_cast<int>(std::count(text.begin(), text.begin() + static_cast<long long>(pos), '\n')),
                              static_cast<int>(pos - (lineStart == std::string::npos ? 0 : lineStart + 1)));
    };
    auto rename = [](std::string params, std::string_view name) {
        return params.insert(1, "\"newName\":\"" + std::string(name) + "\",");
    };
    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Request(2, "textDocument/rename", rename(at("Scripts/common.loom", "Boost"), "Lift"));
    in += Request(3, "textDocument/rename", rename(at("Mods/A/Scripts/a.loom", "Boost"), "Lift"));
    in += Request(4, "textDocument/references",
                  at("Scripts/use.loom", "Boost").insert(1, "\"context\":{\"includeDeclaration\":true},"));
    in += Request(5, "textDocument/rename", rename(at("Mods/A/Scripts/a.loom", "Own"), "Mine"));
    in += Request(7, "textDocument/rename", rename(at("Mods/A/Scripts/a.loom", "Ping"), "Poke"));
    in += Request(6, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    const std::string marker = "loom_lsp_mod_rename_test/";
    auto relOf = [&](const std::string& uri) {
        const size_t m = uri.find(marker);
        return m == std::string::npos ? uri : uri.substr(m + marker.size());
    };
    // 이름 바꾸기 응답 → 상대 경로마다 고칠 자리
    auto changesOf = [&](int id) {
        std::map<std::string, std::vector<const loom::JsonValue*>> out;
        const loom::JsonValue* m = ResponseTo(messages, id);
        const loom::JsonValue* result = m ? m->Find("result") : nullptr;
        const loom::JsonValue* changes = result && result->IsObject() ? result->Find("changes") : nullptr;
        if (changes && changes->IsObject()) {
            for (const auto& [uri, list] : changes->Members()) {
                for (const loom::JsonValue& edit : list.Items()) {
                    out[relOf(uri)].push_back(&edit);
                }
            }
        }
        return out;
    };
    auto keys = [](const std::map<std::string, std::vector<const loom::JsonValue*>>& m) {
        std::string out;
        for (const auto& [rel, list] : m) {
            out += rel + "(" + std::to_string(list.size()) + ") ";
        }
        return out;
    };
    const auto fromBase = changesOf(2);
    const auto fromMod = changesOf(3);
    const auto modOnly = changesOf(5);
    std::string references;
    if (const loom::JsonValue* m = ResponseTo(messages, 4)) {
        Flatten(*m, references);
    }

    // 바꾼 결과를 원문에 적용해(뒤 자리부터, ASCII 라 UTF-16 칸이 바이트다) 기본, 기본 + 모드 하나(같은 상대 경로는 모드 파일로
    // 바꾼다)마다 다시 컴파일한다. 컴파일 오류와 옛 이름이 남은 파일을 돌려준다
    auto offsetOf = [](const std::string& text, const loom::JsonValue& pos) {
        int64_t line = 0, character = 0;
        pos.Find("line")->GetInt64(line);
        pos.Find("character")->GetInt64(character);
        size_t offset = 0;
        for (int64_t l = 0; l < line; l++) {
            offset = text.find('\n', offset) + 1;
        }
        return offset + static_cast<size_t>(character);
    };
    auto applyAndCompile = [&](const std::map<std::string, std::vector<const loom::JsonValue*>>& changes,
                               const std::string& oldName, const std::string& newName) {
        std::map<std::string, std::string> renamed = files;
        for (const auto& [rel, list] : changes) {
            std::vector<std::pair<size_t, size_t>> spans;
            for (const loom::JsonValue* edit : list) {
                const loom::JsonValue* range = edit->Find("range");
                spans.emplace_back(offsetOf(renamed[rel], *range->Find("start")), offsetOf(renamed[rel], *range->Find("end")));
            }
            std::sort(spans.rbegin(), spans.rend());
            for (const auto& [start, end] : spans) {
                renamed[rel].replace(start, end - start, newName);
            }
        }
        std::string problems;
        for (const std::string mod : {"", "Mods/A/Scripts/", "Mods/B/Scripts/", "Mods/C/Scripts/"}) {
            std::map<std::string, Project::FileInput> byName;
            for (const auto& [rel, text] : renamed) {
                if (rel.starts_with("Scripts/")) {
                    byName.try_emplace(rel.substr(8), Project::FileInput{rel, text, 0});
                } else if (!mod.empty() && rel.starts_with(mod)) {
                    byName[rel.substr(mod.size())] = {rel, text, 1};
                }
            }
            std::vector<Project::FileInput> inputs;
            for (auto& [name, file] : byName) {
                inputs.push_back(std::move(file));
            }
            Project project;
            project.Build(std::move(inputs), host);
            for (const loom::Diagnostic& d : project.Compile()) {
                problems += "[" + (mod.empty() ? std::string("기본") : mod) + "] " + loom::FormatDiagnostic(d) + "\n";
            }
        }
        for (const auto& [rel, text] : renamed) {
            if (text.find(oldName) != std::string::npos) {
                problems += "[" + oldName + " 이 남았다] " + rel + "\n";
            }
        }
        return problems;
    };
    const auto fromMember = changesOf(7);
    const std::string boostProblems = applyAndCompile(fromBase, "Boost", "Lift");
    const std::string pingProblems = applyAndCompile(fromMember, "Ping", "Poke");
    const std::string all = "Mods/A/Scripts/a.loom(1) Mods/B/Scripts/b.loom(1) Mods/C/Scripts/common.loom(2) "
                            "Scripts/common.loom(2) Scripts/use.loom(1) ";
    return Expect(keys(fromBase) == all, reason, "기본 폴더에서 바꾸면 모든 모드 폴더의 같은 이름을 고친다: " + keys(fromBase)) &&
           Expect(boostProblems.empty(), reason, "기본 폴더에서 Boost 를 바꾼 뒤: " + boostProblems) &&
           Expect(keys(fromMod) == all, reason, "모드 파일의 쓴 자리에서 바꿔도 같은 파일을 고친다: " + keys(fromMod)) &&
           Expect(references.find("/Mods/A/Scripts/a.loom") != std::string::npos &&
                      references.find("/Mods/B/Scripts/b.loom") != std::string::npos &&
                      references.find("/Mods/C/Scripts/common.loom") != std::string::npos,
                  reason, "기본 폴더 파일의 참조 찾기가 모드 폴더 파일을 넣는다: " + references) &&
           Expect(keys(modOnly) == "Mods/A/Scripts/a.loom(1) ", reason,
                  "모드에만 있는 선언은 그 모드 파일만 고친다: " + keys(modOnly)) &&
           Expect(keys(fromMember) == "Mods/A/Scripts/a.loom(1) Mods/B/Scripts/b.loom(1) Mods/C/Scripts/common.loom(2) "
                                      "Scripts/common.loom(2) ",
                  reason, "모드의 자손 멤버에서 바꾸면 기본 조상 멤버와 다른 모드의 같은 자리도 고친다: " + keys(fromMember)) &&
           Expect(pingProblems.empty(), reason, "모드의 자손 멤버 Ping 을 바꾼 뒤: " + pingProblems);
}

// 모드 프로젝트의 대소문자 진단: 앞선 층과 대소문자만 다른 모드 파일은 그 .loom 의 첫 줄 맨 앞에 오류가 간다. 검사는 게임처럼 앞 모드를
// 모두 얹어 보고(오류 모드는 없는 것으로), 같은 경로 바꾸기는 진단이 없으며 분석은 오류가 있어도 계속한다. 앞 모드에 파일이 생기면
// 뒤 모드를 다시 검사한다
bool RunLspModCaseTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_mod_case_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const std::map<std::string, std::string> files = {
        {"Scripts/Boss.loom", "script Boss { initial state Idle {} }\n"},
        {"Scripts/Core.loom", "const int CORE = 1;\n"},
        {"Mods/A/Scripts/Extra.loom", "const int EXTRA_A = 1;\n"},
        {"Mods/A/Scripts/core.loom", "const int CORE_A = 2;\n"},  // 기본 Core.loom 과 대소문자만 다르다
        {"Mods/B/Scripts/extra.loom", "const int EXTRA_B = 3;\n"},  // 빠진 A 의 Extra.loom 과는 견주지 않는다
        {"Mods/C/Scripts/Boss.loom", "script Boss { initial state Run {} }\n"},  // 같은 경로 바꾸기
        {"Mods/D/Scripts/d.loom", "const int D = 4;\n"},
        {"Mods/E/Scripts/Fresh.loom", "const int FRESH_E = 5;\n"},  // D 에 fresh.loom 이 생기면 오류다
        {"Mods/G/Scripts/Gate.loom", "const int GATE_G = 8;\n"},
        {"Mods/f/Scripts/gate.loom", "const int GATE_F = 9;\n"},  // 바이트 순서로 G 뒤다. 문서는 대문자 Mods/F 로 연다
    };
    loom::FakeWorld world;
    fs::create_directories(dir, ec);
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << MakeLspHost(world).ExportManifestJson();
    for (const auto& [rel, text] : files) {
        fs::create_directories((dir / rel).parent_path(), ec);
        std::ofstream(dir / rel, std::ios::binary) << text;
    }
    auto open = [&](const std::string& rel, const std::string& text) {
        return Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + Uri(dir / rel) +
                                                        "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(text) +
                                                        "\"}}");
    };
    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    for (const char* rel : {"Mods/A/Scripts/Extra.loom", "Mods/B/Scripts/extra.loom", "Mods/C/Scripts/Boss.loom",
                            "Mods/D/Scripts/d.loom", "Mods/E/Scripts/Fresh.loom"}) {
        in += open(rel, files.at(rel));
    }
    // 디스크에 없는 새 파일을 앞 모드 D 에 연다
    in += open("Mods/D/Scripts/fresh.loom", "const int FRESH_D = 7;\n");
    // 대소문자를 가리지 않는 파일 시스템에서만 URI 와 디스크 폴더 이름의 대소문자가 다를 수 있다
    const bool caseInsensitiveFs = fs::exists(dir / "Mods/F/Scripts/gate.loom", ec);
    if (caseInsensitiveFs) {
        in += open("Mods/F/Scripts/gate.loom", files.at("Mods/f/Scripts/gate.loom"));
    }
    in += Request(2, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    // URI 꼬리("/Mods/...") → 그 URI 로 보낸 진단 목록들(보낸 순서). 진단 하나는 "줄:칸 메시지"
    std::map<std::string, std::vector<std::vector<std::string>>> published;
    for (const loom::JsonValue& m : messages) {
        const loom::JsonValue* method = m.Find("method");
        const loom::JsonValue* params = m.Find("params");
        if (!method || method->AsString() != "textDocument/publishDiagnostics" || !params) {
            continue;
        }
        const std::string& uri = params->Find("uri")->AsString();
        const size_t mods = uri.find("/Mods/");
        std::vector<std::string>& list = published[mods == std::string::npos ? uri : uri.substr(mods)].emplace_back();
        for (const loom::JsonValue& d : params->Find("diagnostics")->Items()) {
            int64_t line = -1, character = -1;
            const loom::JsonValue* start = d.Find("range")->Find("start");
            start->Find("line")->GetInt64(line);
            start->Find("character")->GetInt64(character);
            list.push_back(std::to_string(line) + ":" + std::to_string(character) + " " + d.Find("message")->AsString());
        }
    }
    auto last = [&](const std::string& tail) {
        auto it = published.find(tail);
        return it == published.end() || it->second.empty() ? std::vector<std::string>{"(보낸 적 없음)"} : it->second.back();
    };
    auto show = [](const std::vector<std::string>& list) {
        std::string out;
        for (const std::string& s : list) {
            out += "[" + s + "] ";
        }
        return out;
    };
    const auto& eHistory = published["/Mods/E/Scripts/Fresh.loom"];
    const bool eCleanFirst = !eHistory.empty() && eHistory.front().empty();
    return Expect(last("/Mods/A/Scripts/core.loom") ==
                      std::vector<std::string>{"0:0 앞선 층의 파일과 대소문자만 다르다: core.loom (앞선 층: Core.loom)"},
                  reason, "대소문자만 다른 모드 파일은 그 파일 첫 줄 맨 앞에 오류 하나: " + show(last("/Mods/A/Scripts/core.loom"))) &&
           Expect(last("/Mods/A/Scripts/Extra.loom").empty(), reason,
                  "같은 모드의 다른 파일은 진단이 없다(분석은 계속한다): " + show(last("/Mods/A/Scripts/Extra.loom"))) &&
           Expect(last("/Mods/B/Scripts/extra.loom").empty(), reason,
                  "오류로 빠진 앞 모드의 파일과는 견주지 않는다: " + show(last("/Mods/B/Scripts/extra.loom"))) &&
           Expect(last("/Mods/C/Scripts/Boss.loom").empty(), reason,
                  "같은 경로 바꾸기는 진단이 없다(기본 Boss 와 겹친다는 오류도 없다): " + show(last("/Mods/C/Scripts/Boss.loom"))) &&
           Expect(eCleanFirst &&
                      last("/Mods/E/Scripts/Fresh.loom") ==
                          std::vector<std::string>{"0:0 앞선 층의 파일과 대소문자만 다르다: Fresh.loom (앞선 층: fresh.loom)"},
                  reason, "앞 모드에 대소문자만 다른 파일이 생기면 뒤 모드를 다시 검사한다: " + show(last("/Mods/E/Scripts/Fresh.loom"))) &&
           Expect(!caseInsensitiveFs ||
                      last("/Mods/F/Scripts/gate.loom") ==
                          std::vector<std::string>{"0:0 앞선 층의 파일과 대소문자만 다르다: gate.loom (앞선 층: Gate.loom)"},
                  reason, "모드 자리는 URI 대소문자가 아니라 게임 순서(폴더 f 는 G 뒤)로 정한다: " + show(last("/Mods/F/Scripts/gate.loom")));
}

bool RunLspEdgeCasesTest(std::string& reason) {
    // 1. 초기값에 TokenKind::Error 가 있어도 InitializerText 가 크래시하지 않는다
    {
        loom::Host host;
        loom::AddStandardLibrary(host);
        loom::lsp::Project proj;
        proj.Build({{"err.loom", "script Err {\n    string s = \"unterminated\n    int x = &\n}\n"}}, host);
    }

    // 2. Host::Add 중복 인자 이름 및 탭 트림 검증
    {
        loom::Host host;
        std::string err;
        int dupIdx = host.Bind("Dup(x, x)", [](int64_t, int64_t) {}, &err);
        if (!Expect(dupIdx < 0, reason, "중복 인자 이름은 거부한다")) {
            return false;
        }
        int tabIdx = host.Bind("TabTrim(\ta\t,\tb\t)", [](int64_t, int64_t) {}, &err);
        if (!Expect(tabIdx >= 0, reason, "탭 공백 트림: " + err)) {
            return false;
        }
    }

    // 3. 잘못된 Content-Length 에 크래시 없이 종료
    for (const char* badHeader : {"Content-Length: -1\r\n\r\n{}", "Content-Length: abc\r\n\r\n{}",
                                  "Content-Length: 999999999\r\n\r\n{}"}) {
        std::istringstream badIn(badHeader);
        std::ostringstream badOut;
        int badCode = loom::lsp::RunServer(badIn, badOut);
        if (!Expect(badCode == 1, reason, "잘못된 Content-Length 는 exit 없이 종료")) {
            return false;
        }
    }

    // 4. BOM + 한글 UTF-16 왕복, 단독 파일 didClose 진단 해제
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "loom_lsp_edge_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    auto writeText = [](const fs::path& p, const std::string& s) {
        std::ofstream f(p, std::ios::binary);
        f.write(s.data(), static_cast<std::streamsize>(s.size()));
    };

    loom::Host host1;
    loom::AddStandardLibrary(host1);
    host1.Bind("Ping(val)", [](int64_t val) { return val; });
    writeText(dir / "host_manifest.json", host1.ExportManifestJson());

    // UTF-8 BOM + 한글 주석 뒤 Ping 호출
    std::string mainText = "\xEF\xBB\xBFscript Main { void Ready() { /* 한글 */ Ping(1); } }\n";
    writeText(dir / "Main.loom", mainText);
    std::string soloText = "script Solo { int x = unknownVar; }\n";
    // 단독 파일은 매니페스트·다른 스크립트가 없는 따로 떨어진 폴더에 둔다. 같은 폴더면 프로젝트 파일로 잡혀 닫아도 디스크 진단이 남는다
    fs::path soloDir = fs::temp_directory_path() / "loom_lsp_edge_solo";
    fs::remove_all(soloDir, ec);
    fs::create_directories(soloDir, ec);
    writeText(soloDir / "Solo.loom", soloText);

    std::string mainUri = Uri(dir / "Main.loom");
    std::string soloUri = Uri(soloDir / "Solo.loom");
    // 1행: "script Main { void Ready() { /* 한글 */ Ping(1); } }" -> 'Ping' 시작 UTF-16 칸 계산
    std::string lineNoBom = "script Main { void Ready() { /* 한글 */ ";
    int pingUtf16Col = 0;
    for (size_t i = 0; i < lineNoBom.size();) {
        unsigned char c = static_cast<unsigned char>(lineNoBom[i]);
        int len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
        pingUtf16Col += (len == 4 ? 2 : 1);
        i += static_cast<size_t>(len);
    }

    // 매니페스트 mtime 변경을 확실히 하기 위해 먼저 initialize + didOpen 후 매니페스트를 덮어쓴다
    std::string in1 = Request(1, "initialize", "{\"capabilities\":{}}") + Notification("initialized", "{}") +
                      Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + mainUri +
                                                             "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" +
                                                             Escape(mainText) + "\"}}") +
                      Request(2, "textDocument/hover", PositionParams(mainUri, 0, pingUtf16Col + 1)) +
                      Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + soloUri +
                                                             "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" +
                                                             Escape(soloText) + "\"}}") +
                      Notification("textDocument/didClose", "{\"textDocument\":{\"uri\":\"" + soloUri + "\"}}") +
                      Request(3, "shutdown", "null") + Notification("exit", "null");
    std::istringstream input1(in1);
    std::ostringstream output1;
    int code1 = loom::lsp::RunServer(input1, output1);
    std::vector<loom::JsonValue> msgs1 = SplitMessages(output1.str());

    // 호스트 매니페스트를 디스크에서 바꾼 뒤 didChangeWatchedFiles 없이 hover 요청해도 UAF 없이 동작하는지 확인
    // (단일 서버 세션 내에서 LoadHost 가 dirty=true 를 세우는지 검증)
    fs::remove_all(dir, ec);
    fs::remove_all(soloDir, ec);

    std::string hoverStr;
    if (const loom::JsonValue* h = ResponseTo(msgs1, 2)) {
        Flatten(*h, hoverStr);
    }
    bool soloCleared = false;
    for (const loom::JsonValue& m : msgs1) {
        if (const loom::JsonValue* method = m.Find("method"); method && method->AsString() == "textDocument/publishDiagnostics") {
            const loom::JsonValue* p = m.Find("params");
            if (p) {
                const loom::JsonValue* u = p->Find("uri");
                const loom::JsonValue* d = p->Find("diagnostics");
                if (u && u->AsString() == soloUri && d && d->IsArray() && d->Items().empty()) {
                    soloCleared = true;
                }
            }
        }
    }
    return Expect(code1 == 0, reason, "엣지 케이스 서버 정상 종료") &&
           Expect(hoverStr.find("int Ping(int val)") != std::string::npos, reason,
                  "BOM + 한글 뒤 hover UTF-16 왕복: " + hoverStr) &&
           Expect(soloCleared, reason, "단독 파일 didClose 시 빈 진단 발행");
}

// 매니페스트의 tickRate 로 분석한다: 초 리터럴·TickRate 설명이 그 값을 쓰고, 진단 컴파일도 Build 에 준 틱 레이트로 한다
bool RunLspManifestTickRateTest(std::string& reason) {
    constexpr int kRate = 30;  // 기본값과 다른 아무 값
    fs::path dir = fs::temp_directory_path() / "loom_lsp_tick_rate_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts", ec);
    loom::FakeWorld world;
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << MakeLspHost(world).ExportManifestJson(kRate);
    const std::string script = "script Timer\n{\n    int delay = 0.5s;\n    int rate = TickRate;\n}\n";
    std::ofstream(dir / "Scripts" / "t.loom", std::ios::binary) << script;
    const std::string uri = Uri(dir / "Scripts" / "t.loom");

    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + uri +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(script) + "\"}}");
    in += Request(2, "textDocument/hover", PositionParams(uri, 2, static_cast<int>(std::string_view("    int delay = ").size()) + 1));
    in += Request(3, "textDocument/hover", PositionParams(uri, 3, static_cast<int>(std::string_view("    int rate = ").size()) + 1));
    in += Request(4, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);
    auto text = [](const loom::JsonValue* m) {
        std::string flat;
        if (m) {
            Flatten(*m, flat);
        }
        return flat;
    };
    const std::string seconds = text(ResponseTo(messages, 2));
    const std::string rate = text(ResponseTo(messages, 3));
    const std::string expectedTicks = std::to_string(kRate / 2) + "틱 (초당 " + std::to_string(kRate) + "틱 기준)";
    if (!Expect(seconds.find(expectedTicks) != std::string::npos, reason, "초 리터럴 hover: " + seconds) ||
        !Expect(rate.find("const int TickRate = " + std::to_string(kRate)) != std::string::npos, reason,
                "TickRate hover: " + rate)) {
        return false;
    }

    // 진단 컴파일이 Build 의 틱 레이트를 쓰는지: 컴파일러가 거부하는 틱 레이트를 주면 그 오류가 나온다
    loom::lsp::Project project;
    const loom::Host host;
    project.Build({{"t.loom", script}}, host, 0);
    bool rejected = false;
    for (const loom::Diagnostic& d : project.Compile()) {
        rejected = rejected || d.message.find("tickRate") != std::string::npos;
    }
    return Expect(rejected, reason, "진단 컴파일이 Build 에 준 틱 레이트를 쓴다");
}

// 호스트 정의는 매니페스트에 실린 등록 파일(source)로 간다. 폴더 깊이·구조와 상관없고, 매니페스트 폴더 바로 아래에 같은 이름을
// 등록한 다른 파일이 있어도 source 파일이 이긴다
bool RunLspManifestHostSourceTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_host_source_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts", ec);
    auto writeHost = [&](const fs::path& rel, std::string_view doc) {
        fs::create_directories((dir / rel).parent_path(), ec);
        std::ofstream(dir / rel, std::ios::binary) << "void Register(Host& host) {\n    // " << doc
                                                   << "\n    host.Bind(\"Mix(a, b)\", Mix);\n}\n";
    };
    const fs::path deep = fs::path("Plugins") / "Game" / "Source" / "Game" / "Private" / "World" / "Rules" / "GameHost.cpp";
    writeHost("Host.cpp", "매니페스트 폴더의 다른 등록");
    writeHost(deep, "실제 등록");

    loom::Host host;
    loom::AddStandardLibrary(host);
    loom::HostFunction mix;
    mix.name = "Mix(a, b)";
    mix.params = {loom::HostType::Float, loom::HostType::Float};
    mix.returns = loom::HostType::Float;
    mix.callback = [](loom::HostCall&, std::string&) { return true; };
    const std::u8string deepPath = (dir / deep).generic_u8string();
    mix.source = std::string(deepPath.begin(), deepPath.end());
    std::string err;
    if (!Expect(host.Add(std::move(mix), &err) >= 0, reason, "Mix 등록: " + err) ||
        !Expect(loom::WriteHostManifest(host, dir / "host_manifest.json", err, loom::kDefaultTickRate), reason,
                "매니페스트 쓰기: " + err)) {
        return false;
    }
    const std::string script = "script A\n{\n    float m = Mix(1.0, 2.0);\n}\n";
    std::ofstream(dir / "Scripts" / "a.loom", std::ios::binary) << script;
    const std::string uri = Uri(dir / "Scripts" / "a.loom");
    const int col = static_cast<int>(std::string_view("    float m = ").size()) + 1;

    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + uri +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(script) + "\"}}");
    in += Request(2, "textDocument/definition", PositionParams(uri, 2, col));
    in += Request(3, "textDocument/hover", PositionParams(uri, 2, col));
    in += Request(4, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    std::string manifest;
    {
        std::ifstream mf(dir / "host_manifest.json", std::ios::binary);
        manifest.assign(std::istreambuf_iterator<char>(mf), std::istreambuf_iterator<char>());
    }
    fs::remove_all(dir, ec);
    auto text = [](const loom::JsonValue* m) {
        std::string flat;
        if (m) {
            Flatten(*m, flat);
        }
        return flat;
    };
    const std::string definition = text(ResponseTo(messages, 2));
    const std::string hover = text(ResponseTo(messages, 3));
    const std::u8string rel = deep.generic_u8string();
    return Expect(manifest.find("\"source\": \"" + std::string(rel.begin(), rel.end()) + "\"") != std::string::npos, reason,
                  "매니페스트에 매니페스트 폴더 기준 등록 파일이 실린다") &&
           Expect(definition.find("World/Rules/GameHost.cpp") != std::string::npos, reason,
                  "정의는 source 의 등록 자리: " + definition) &&
           Expect(hover.find("실제 등록") != std::string::npos, reason, "설명은 source 등록 자리의 주석: " + hover);
}

// 호스트 함수의 enum 타입 인자·반환: hover·인자 도움말이 enum 타입을 보이고, 진단이 컴파일러와 같고, 매니페스트만으로 복원한
// 호스트도 같다. 서버는 반환 enum 타입을 앞에 적은 등록("타입 이름(")의 이름 자리로 간다
bool RunLspHostEnumTypeTest(std::string& reason) {
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    host.Bind("Facing Spin(Facing from, turns)", [](int64_t from, int64_t) -> int64_t { return from; });
    std::string err;
    loom::Host restored;
    std::string manifest = host.ExportManifestJson();
    if (!Expect(restored.ImportManifestJson(manifest, &err), reason, "매니페스트 읽기: " + err)) {
        return false;
    }
    const std::string source = "Facing f = Flip(Facing.Left);\nvar g = Spin(f, 2);\nprint(Heading);\nSpin(1, 2);\n";
    const std::string editing = "Facing f = Flip(Facing.Left);\nSpin(f, \n";
    for (const loom::Host* h : {&host, &restored}) {
        const std::string which = h == &host ? "등록한 호스트" : "매니페스트 호스트";
        Project project;
        project.Build({{"a.loom", source}}, *h);
        auto hover = [&](std::string_view needle) {
            std::optional<loom::lsp::HoverResult> hv = project.Hover(0, project.PositionOf(0, source.find(needle)));
            return hv ? hv->markdown : std::string();
        };
        const std::string flip = hover("Flip(");
        const std::string heading = hover("Heading");
        const std::string local = hover("g = Spin");
        const std::vector<loom::Diagnostic> diagnostics = project.Compile();
        Project typing;
        typing.Build({{"a.loom", editing}}, *h);
        std::optional<loom::lsp::SignatureResult> sig = typing.Signature(0, typing.PositionOf(0, editing.find("Spin(f, ") + 8));
        const std::string firstParam =
            sig && !sig->params.empty() ? sig->label.substr(sig->params[0].first, sig->params[0].second - sig->params[0].first)
                                        : std::string();
        if (!Expect(flip.find("Facing Flip(Facing dir)") != std::string::npos, reason, which + " hover 의 enum 타입: " + flip) ||
            !Expect(heading.find("Facing Heading") != std::string::npos, reason, which + " 속성 hover 의 enum 타입: " + heading) ||
            !Expect(local.find("Facing g") != std::string::npos, reason, which + " enum 반환에서 짐작한 지역 타입: " + local) ||
            !Expect(sig && sig->label == "Facing Spin(Facing from, int turns)" && firstParam == "Facing from" &&
                        sig->activeParameter == 1,
                    reason, which + " 인자 도움말: " + (sig ? sig->label : std::string("(없음)"))) ||
            !Expect(diagnostics.size() == 1 && diagnostics[0].line == 4 &&
                        diagnostics[0].message == "인자 타입이 맞지 않는다(기대: Facing, 받은 값: int)",
                    reason, which + " 진단: " + (diagnostics.empty() ? std::string("(없음)") : diagnostics[0].message))) {
            return false;
        }
    }

    // 서버: 이 파일에서 등록한 Spin 의 source 를 매니페스트 폴더의 Host.cpp 로 바꿔 적고, 그 등록 자리(이름 낱말)로 가는지 본다
    fs::path dir = fs::temp_directory_path() / "loom_lsp_host_enum_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts", ec);
    const std::string selfSource = "\"source\": \"" + Escape(std::source_location::current().file_name()) + "\"";
    for (size_t at = manifest.find(selfSource); at != std::string::npos; at = manifest.find(selfSource, at)) {
        manifest.replace(at, selfSource.size(), "\"source\": \"Host.cpp\"");
    }
    const std::string registration = "    host.Bind(\"Facing Spin(Facing from, turns)\", Spin);\n";
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << manifest;
    std::ofstream(dir / "Host.cpp", std::ios::binary) << "void Register(Host& host) {\n    // 방향을 돌린다\n" << registration << "}\n";
    std::ofstream(dir / "Scripts" / "a.loom", std::ios::binary) << source;
    const std::string uri = Uri(dir / "Scripts" / "a.loom");
    const int spinCol = static_cast<int>(std::string_view("var g = ").size()) + 1;

    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + uri +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(source) + "\"}}");
    in += Request(2, "textDocument/definition", PositionParams(uri, 1, spinCol));
    in += Request(3, "textDocument/hover", PositionParams(uri, 1, spinCol));
    in += Request(4, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);
    auto text = [](const loom::JsonValue* m) {
        std::string flat;
        if (m) {
            Flatten(*m, flat);
        }
        return flat;
    };
    // 정의 응답의 시작 자리(0 부터). 못 읽으면 -1
    int64_t line = -1;
    int64_t character = -1;
    if (const loom::JsonValue* response = ResponseTo(messages, 2)) {
        const loom::JsonValue* result = response->Find("result");
        const loom::JsonValue* range = result && result->IsObject() ? result->Find("range") : nullptr;
        const loom::JsonValue* start = range ? range->Find("start") : nullptr;
        if (start) {
            if (const loom::JsonValue* v = start->Find("line")) {
                v->GetInt64(line);
            }
            if (const loom::JsonValue* v = start->Find("character")) {
                v->GetInt64(character);
            }
        }
    }
    const std::string definition = text(ResponseTo(messages, 2));
    const std::string hover = text(ResponseTo(messages, 3));
    std::string diagnostics;
    for (const loom::JsonValue& m : messages) {
        if (const loom::JsonValue* method = m.Find("method"); method && method->AsString() == "textDocument/publishDiagnostics") {
            diagnostics += text(&m);
        }
    }
    return Expect(definition.find("Host.cpp") != std::string::npos && line == 2 &&
                      character == static_cast<int64_t>(registration.find("Spin(")),
                  reason, "반환 enum 타입을 앞에 적은 등록의 이름 자리: " + definition + std::to_string(line) + ":" + std::to_string(character)) &&
           Expect(hover.find("Facing Spin(Facing from, int turns)") != std::string::npos && hover.find("방향을 돌린다") != std::string::npos,
                  reason, "서버 hover 의 enum 타입과 C++ 주석: " + hover) &&
           Expect(diagnostics.find("인자 타입이 맞지 않는다(기대: Facing, 받은 값: int)") != std::string::npos, reason,
                  "서버 진단: " + diagnostics);
}

bool RunLspBomPositionTest(std::string& reason) {
    loom::lsp::Project project;
    const loom::Host host;
    project.Build({{"bom.loom", "\xEF\xBB\xBFscript A { int x = 1; }"}}, host);
    const loom::lsp::Position p0 = project.PositionOf(0, 0);
    const loom::lsp::Position p2 = project.PositionOf(0, 2);
    const loom::lsp::Position p3 = project.PositionOf(0, 3);
    return Expect(p0.line == 1 && p0.column == 1, reason, "BOM 오프셋 0 위치") &&
           Expect(p2.line == 1 && p2.column == 1, reason, "BOM 오프셋 2 위치") &&
           Expect(p3.line == 1 && p3.column == 1, reason, "BOM 오프셋 3 위치");
}

bool RunLspSkipDirsTest(std::string& reason) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "loom_lsp_skip_dirs_test";
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts", ec);

    const std::string manifest = R"({"functions":[],"enums":[]})";
    {
        std::ofstream mf(dir / "host_manifest.json", std::ios::binary);
        mf << manifest;
        std::ofstream sf(dir / "Scripts" / "Main.loom", std::ios::binary);
        sf << "script MainHero {}\n";
    }
    const char* skipped[] = {"Binaries", "Intermediate", "Saved", "DerivedDataCache", "External/Loom/Sample"};
    for (int i = 0; i < 5; ++i) {
        const fs::path sub = dir / skipped[i];
        fs::create_directories(sub / "Scripts", ec);
        std::ofstream mf(sub / "host_manifest.json", std::ios::binary);
        mf << manifest;
        std::ofstream sf(sub / "Scripts" / "Sub.loom", std::ios::binary);
        sf << "script Ignored" << i << " {}\n";
    }

    const std::string in =
        Request(1, "initialize", "{\"processId\":null,\"rootUri\":\"" + Uri(dir) + "\",\"capabilities\":{}}") +
        Notification("initialized", "{}") +
        Request(2, "workspace/symbol", "{\"query\":\"\"}") +
        Request(3, "shutdown", "null") +
        Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    const int code = loom::lsp::RunServer(input, output);
    const std::vector<loom::JsonValue> msgs = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    std::string symbols;
    if (const loom::JsonValue* r = ResponseTo(msgs, 2)) {
        Flatten(*r, symbols);
    }
    return Expect(code == 0, reason, "skip_dirs 서버 정상 종료") &&
           Expect(symbols.find("MainHero") != std::string::npos, reason, "정상 프로젝트 심볼 포함: " + symbols) &&
           Expect(symbols.find("Ignored") == std::string::npos, reason, "건너뛴 폴더 심볼 제외: " + symbols);
}

// namespace·private 키워드 호버, 한정 이름 정의 이동·완성·인자 도움말, 다른 파일 조상의 멤버 찾기를 확인한다
bool RunLspNamespacePrivateTest(std::string& reason) {
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    const std::string baseSrc = R"(private const int SECRET = 100;
script Boss {
    public int hp = 100;
    public int armor = 5;
    initial state Idle {}
}
)";
    const std::string modASrc = R"(namespace ModA;
enum Kind { Fast = 3, Heavy = 7 }
record Stat { int dmg; }
const int BONUS = 5;
private const int SECRET = 1;
int Compute(Kind k) { return BONUS + SECRET + k; }
script Laser : Boss {
    initial state Ready {}
}
)";
    const std::string userSrc = R"(const ModA.Stat DEF_STAT = { dmg = ModA.BONUS };
script Rager : Boss {
    public int hp = 200;
    state Rage {
        enter {
            armor = ModA.Compute(ModA.Kind.Heavy) + ModA.BONUS;
            go Idle;
        }
    }
}
script Sub : ModA.Laser {
    initial state Go {
        enter {
            ModA.Stat s = DEF_STAT;
            print(s.dmg);
        }
    }
}
)";
    Project project;
    project.Build({{"base.loom", baseSrc, 0}, {"mod_a.loom", modASrc, 1}, {"user.loom", userSrc, 1}}, host);

    auto at = [&](int file, std::string_view text, std::string_view needle, int offset = 0) -> Position {
        size_t pos = text.find(needle);
        return pos == std::string::npos ? Position{} : project.PositionOf(file, pos + static_cast<size_t>(offset));
    };

    // 1) 새 키워드 호버 설명(IsKeyword·KeywordDoc)
    auto hNs = project.Hover(1, at(1, modASrc, "namespace"));
    auto hPriv = project.Hover(0, at(0, baseSrc, "private"));
    if (!Expect(hNs && hNs->markdown.find("네임스페이스") != std::string::npos, reason, "namespace 키워드 호버") ||
        !Expect(hPriv && hPriv->markdown.find("비공개") != std::string::npos, reason, "private 키워드 호버")) {
        return false;
    }

    // 2) 한정 이름 정의 이동(ModA.Compute, ModA.Kind.Heavy, ModA.Stat, ModA.Laser)
    int computeId = project.SymbolAt(2, at(2, userSrc, "ModA.Compute", 5));
    int heavyId = project.SymbolAt(2, at(2, userSrc, "ModA.Kind.Heavy", 10));
    int statId = project.SymbolAt(2, at(2, userSrc, "ModA.Stat", 5));
    int laserId = project.SymbolAt(2, at(2, userSrc, "ModA.Laser", 5));
    if (!Expect(computeId >= 0 && project.Sym(computeId).file == 1 && project.Sym(computeId).name == "Compute", reason,
                "ModA.Compute 정의 이동") ||
        !Expect(heavyId >= 0 && project.Sym(heavyId).file == 1 && project.Sym(heavyId).name == "Heavy", reason,
                "ModA.Kind.Heavy 정의 이동") ||
        !Expect(statId >= 0 && project.Sym(statId).file == 1 && project.Sym(statId).name == "Stat", reason,
                "ModA.Stat 타입 정의 이동") ||
        !Expect(laserId >= 0 && project.Sym(laserId).file == 1 && project.Sym(laserId).name == "Laser", reason,
                "ModA.Laser 상속 정의 이동")) {
        return false;
    }

    // 3) private 심볼은 자기 파일의 선언을 가리켜야 한다
    int privUse = project.SymbolAt(1, at(1, modASrc, "+ SECRET", 2));
    if (!Expect(privUse >= 0 && project.Sym(privUse).file == 1 && project.Sym(privUse).isPrivate, reason,
                "mod_a.loom 의 SECRET 는 자기 파일의 private SECRET 를 가리켜야 한다")) {
        return false;
    }

    // 4) 자손 Rager 안에서 다른 파일의 조상 Boss 필드(armor)와 상태(Idle) 정의 이동
    int armorId = project.SymbolAt(2, at(2, userSrc, "armor ="));
    int idleId = project.SymbolAt(2, at(2, userSrc, "go Idle", 3));
    if (!Expect(armorId >= 0 && project.Sym(armorId).file == 0 && project.Sym(armorId).name == "armor", reason,
                "자손 안에서 조상 필드 armor 정의 이동") ||
        !Expect(idleId >= 0 && project.Sym(idleId).file == 0 && project.Sym(idleId).name == "Idle", reason,
                "자손 안에서 조상 상태 Idle 정의 이동")) {
        return false;
    }

    // 5) ModA. 및 ModA.Kind. 멤버 완성 + ModA.Compute( 인자 도움말
    auto nsComp = project.Complete(2, at(2, userSrc, "ModA.Compute", 5));
    bool hasCompute = std::any_of(nsComp.begin(), nsComp.end(), [](const CompletionItem& c) { return c.label == "Compute"; });
    auto enumComp = project.Complete(2, at(2, userSrc, "ModA.Kind.Heavy", 10));
    bool hasHeavy = std::any_of(enumComp.begin(), enumComp.end(), [](const CompletionItem& c) { return c.label == "Heavy"; });
    auto sig = project.Signature(2, at(2, userSrc, "ModA.Compute(ModA.Kind.Heavy", 13));
    return Expect(hasCompute, reason, "ModA. 완성에 Compute 포함") &&
           Expect(hasHeavy, reason, "ModA.Kind. 완성에 Heavy 포함") &&
           Expect(sig && sig->label.find("Compute(") != std::string::npos, reason, "ModA.Compute 인자 도움말");
}

// 이름 바꾸기의 새 이름은 렉서 키워드 표의 철자(namespace·private·public·override 포함)와 언어 내장 이름을 거부하고, 그 밖의 이름은 받는다
bool RunLspRenameKeywordTest(std::string& reason) {
    fs::path dir = fs::temp_directory_path() / "loom_lsp_rename_keyword_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Scripts", ec);
    loom::FakeWorld world;
    std::ofstream(dir / "host_manifest.json", std::ios::binary) << MakeLspHost(world).ExportManifestJson();
    const std::string script = "const int SPEED = 3;\nint Twice() { return SPEED * 2; }\n";
    std::ofstream(dir / "Scripts" / "a.loom", std::ios::binary) << script;
    const std::string uri = Uri(dir / "Scripts" / "a.loom");
    const int col = static_cast<int>(std::string_view("const int ").size());

    const std::vector<std::string> rejected = {"namespace", "private", "public", "override", "script", "TickRate"};
    std::string in;
    in += Request(1, "initialize", "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}");
    in += Notification("initialized", "{}");
    in += Notification("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"" + uri +
                                                   "\",\"languageId\":\"loom\",\"version\":1,\"text\":\"" + Escape(script) + "\"}}");
    for (size_t i = 0; i < rejected.size(); i++) {
        in += Request(10 + static_cast<int>(i), "textDocument/rename",
                      PositionParams(uri, 0, col).insert(1, "\"newName\":\"" + rejected[i] + "\","));
    }
    in += Request(2, "textDocument/rename", PositionParams(uri, 0, col).insert(1, "\"newName\":\"FAST\","));
    in += Request(3, "shutdown", "null");
    in += Notification("exit", "null");
    std::istringstream input(in);
    std::ostringstream output;
    loom::lsp::RunServer(input, output);
    std::vector<loom::JsonValue> messages = SplitMessages(output.str());
    fs::remove_all(dir, ec);

    for (size_t i = 0; i < rejected.size(); i++) {
        const loom::JsonValue* m = ResponseTo(messages, 10 + static_cast<int>(i));
        if (!Expect(m && m->Find("error") && !m->Find("result"), reason, "새 이름 " + rejected[i] + " 는 거부한다")) {
            return false;
        }
    }
    std::string accepted;
    if (const loom::JsonValue* m = ResponseTo(messages, 2); m && m->Find("result")) {
        Flatten(*m, accepted);
    }
    return Expect(accepted.find("FAST") != std::string::npos && accepted.find("a.loom") != std::string::npos, reason,
                  "키워드가 아닌 새 이름은 받는다: " + accepted);
}

// 테스트용 프로젝트 하나. inputs 는 Build 에 준 파일 묶음이고 이름 바꾸기 편집을 그 사본에 적용한다
struct ProjectFixture {
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    std::vector<Project::FileInput> inputs;
    Project project;

    explicit ProjectFixture(std::vector<Project::FileInput> files) : inputs(files) { project.Build(std::move(files), host); }

    // file 의 needle 첫 자리 안쪽(offset 바이트 뒤)의 이름이 가리키는 선언
    int SymbolAt(int file, std::string_view needle, int offset = 1) const {
        size_t at = project.File(file).text.find(needle);
        return at == std::string::npos ? -1 : project.SymbolAt(file, project.PositionOf(file, at + static_cast<size_t>(offset)));
    }

    // symbol 의 References 자리를 모두 newName 으로 바꾼 파일 묶음(서버의 이름 바꾸기와 같은 편집)
    std::vector<Project::FileInput> Renamed(int symbol, std::string_view newName) const {
        std::vector<Project::FileInput> out = inputs;
        std::map<int, std::vector<std::pair<size_t, size_t>>> spans;
        for (const loom::lsp::SymbolLocation& loc : project.References(symbol, true)) {
            spans[loc.file].push_back({project.OffsetOf(loc.file, loc.pos),
                                       project.OffsetOf(loc.file, {loc.pos.line, loc.pos.column + loc.length})});
        }
        for (auto& [file, list] : spans) {
            std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (const auto& [begin, end] : list) {
                out[static_cast<size_t>(file)].text.replace(begin, end - begin, newName);
            }
        }
        return out;
    }

    // symbol 을 newName 으로 바꾼 프로젝트가 오류 없이 컴파일되는가
    bool RenameCompiles(int symbol, std::string_view newName, std::string& reason) const {
        Project renamed;
        renamed.Build(Renamed(symbol, newName), host);
        std::vector<loom::Diagnostic> diagnostics = renamed.Compile();
        if (!diagnostics.empty()) {
            reason = "이름을 " + std::string(newName) + " 로 바꾸면 컴파일 오류: " + diagnostics.front().message;
            return false;
        }
        return true;
    }
};

bool SameLocations(const std::vector<loom::lsp::SymbolLocation>& a, const std::vector<loom::lsp::SymbolLocation>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return x.file == y.file && x.pos == y.pos && x.length == y.length && x.declaration == y.declaration;
    });
}

// 참조 목록에 symbol 의 선언 자리가 있는가
bool HasDeclarationOf(const Project& project, const std::vector<loom::lsp::SymbolLocation>& refs, int symbol) {
    const Symbol& s = project.Sym(symbol);
    return std::any_of(refs.begin(), refs.end(),
                       [&](const auto& r) { return r.file == s.file && r.pos == s.pos && r.declaration; });
}

// 점 앞 이름은 컴파일러처럼 값 이름(지역·필드·상수·enum)만 같은 이름의 네임스페이스를 가린다. 함수 이름은 가리지 않는다
bool RunLspNamespaceReceiverTest(std::string& reason) {
    loom::FakeWorld world;
    loom::Host host = MakeLspHost(world);
    const std::string util = "namespace Util;\nconst int K = 2;\nint Twice(int x) { return x * K; }\n";
    const std::string user = "private int Util() { return 1; }\nint Get() { return Util.K + Util.Twice(Util()); }\n";
    Project project;
    project.Build({{"util.loom", util}, {"user.loom", user}}, host);
    if (std::vector<loom::Diagnostic> d = project.Compile(); !d.empty()) {
        reason = "픽스처가 컴파일되어야 한다: " + d.front().message;
        return false;
    }
    auto at = [&](std::string_view needle, int offset) {
        return project.SymbolAt(1, project.PositionOf(1, user.find(needle) + static_cast<size_t>(offset)));
    };
    const int ns = at("Util.K", 1);
    const int k = at("Util.K", 5);
    const int twice = at("Util.Twice", 6);
    const int call = at("Util())", 1);
    return Expect(ns >= 0 && project.Sym(ns).kind == SymbolKind::Namespace, reason, "Util.K 의 Util 은 네임스페이스") &&
           Expect(k >= 0 && project.Sym(k).kind == SymbolKind::Const && project.Sym(k).file == 0, reason, "Util.K 는 Util 의 상수") &&
           Expect(twice >= 0 && project.Sym(twice).kind == SymbolKind::Function && project.Sym(twice).file == 0, reason,
                  "Util.Twice 는 Util 의 함수") &&
           Expect(call >= 0 && project.Sym(call).kind == SymbolKind::Function && project.Sym(call).file == 1, reason,
                  "Util() 는 같은 파일의 private 함수");
}

// members 가 한 이름인가: 첫 멤버의 참조에 모두의 선언이 있고, 어느 멤버에서 찾아도 참조가 같다
bool IsOneName(const Project& p, const std::vector<int>& members, std::string& reason, std::string_view what) {
    for (int m : members) {
        if (m < 0) {
            reason = std::string(what) + ": 선언을 못 찾았다";
            return false;
        }
    }
    const std::vector<loom::lsp::SymbolLocation> refs = p.References(members.front(), true);
    for (int m : members) {
        if (!HasDeclarationOf(p, refs, m) || !SameLocations(refs, p.References(m, true))) {
            reason = std::string(what) + ": " + p.File(p.Sym(m).file).path + ":" + std::to_string(p.Sym(m).pos.line) +
                     " 의 선언이 묶음에 없거나 참조가 다르다";
            return false;
        }
    }
    return true;
}

// 조상 Mob ← Boss ← Elite. 필드 stun·상태 Stagger 는 Boss 가, 함수 Hit 는 Boss 와 Elite 가 override 로 바꾸고,
// 상태 Chase 는 자손 Elite 가 바꾼다
constexpr std::string_view kSlotBase = R"(script Mob {
    public int stun = 2;
    public void Hit(int damage) { stun -= damage; }
    initial state Chase { enter { Hit(1); go Stagger; } }
    state Stagger { enter { wait stun; go Chase; } }
}
script Boss : Mob {
    override int stun = 4;
    const int ARMOR = 1;
    override void Hit(int damage) { stun -= damage - ARMOR; }
    override state Stagger { enter { Hit(stun); go Chase; } }
}
script Elite : Boss {
    override void Hit(int damage) { stun = damage; }
    override state Chase { update { if (stun > 0) { go Stagger; } } }
}
)";
// 바꿀 수 없는 겹침(상속에서 겹친 상수·시그널, 타입이 다른 필드)은 오류다
constexpr std::string_view kSlotClash = R"(script Base {
    public const int K = 1;
    public signal Ready; public int n = 1;
    initial state Idle { }
}
script Child : Base {
    public const int K = 2;
    public signal Ready; override float n = 1.0;
}
)";

// 자손 스크립트가 override 로 바꾼 멤버는 조상 쪽 멤버와 한 이름이다: 참조가 서로를 포함하고, 어느 멤버에서
// 이름을 바꿔도 묶음 전체가 바뀌어 컴파일이 깨지지 않는다(빠뜨리면 자손의 override 가 바꿀 자리를 잃는다).
// 쓰인 자리는 가장 가까운 선언을 가리킨다. 바꿀 수 없는 겹침은 묶지 않는다
bool RunLspMemberSlotGroupTest(std::string& reason) {
    ProjectFixture fx({{"units.loom", std::string(kSlotBase)}});
    if (std::vector<loom::Diagnostic> d = fx.project.Compile(); !d.empty()) {
        reason = "같은 자리 픽스처가 컴파일되어야 한다: " + d.front().message;
        return false;
    }
    const Project& p = fx.project;
    const int stunMob = fx.SymbolAt(0, "stun = 2");
    const int stunBoss = fx.SymbolAt(0, "stun = 4");
    const int hitMob = fx.SymbolAt(0, "Hit(int damage) { stun -= damage; }");
    const int hitBoss = fx.SymbolAt(0, "Hit(int damage) { stun -= damage - ARMOR");
    const int hitElite = fx.SymbolAt(0, "Hit(int damage) { stun = damage");
    const int staggerMob = fx.SymbolAt(0, "Stagger { enter { wait");
    const int staggerBoss = fx.SymbolAt(0, "Stagger { enter { Hit");
    const int chaseMob = fx.SymbolAt(0, "Chase { enter");
    const int chaseElite = fx.SymbolAt(0, "Chase { update");
    if (!IsOneName(p, {stunMob, stunBoss}, reason, "필드 stun") ||
        !IsOneName(p, {hitMob, hitBoss, hitElite}, reason, "함수 Hit") ||
        !IsOneName(p, {staggerMob, staggerBoss}, reason, "상태 Stagger") ||
        !IsOneName(p, {chaseMob, chaseElite}, reason, "상태 Chase")) {
        return false;
    }
    // 조상·가운데·자손 어느 멤버에서 바꿔도 묶음 전체가 바뀐다
    if (!fx.RenameCompiles(stunBoss, "daze", reason) || !fx.RenameCompiles(hitElite, "Strike", reason) ||
        !fx.RenameCompiles(staggerBoss, "Reel", reason) || !fx.RenameCompiles(chaseMob, "Pursue", reason)) {
        return false;
    }
    if (!Expect(fx.SymbolAt(0, "Hit(stun)") == hitBoss, reason, "Boss 상태의 Hit(stun) 은 Boss 의 Hit 를 가리킨다")) {
        return false;
    }

    ProjectFixture clash({{"clash.loom", std::string(kSlotClash)}});
    const Project& c = clash.project;
    auto apart = [&](std::string_view baseNeedle, std::string_view childNeedle, std::string_view what) {
        const int a = clash.SymbolAt(0, baseNeedle, 0);
        const int b = clash.SymbolAt(0, childNeedle, 0);
        return Expect(a >= 0 && b >= 0 && a != b && !HasDeclarationOf(c, c.References(a, true), b) &&
                          !HasDeclarationOf(c, c.References(b, true), a),
                      reason, what);
    };
    return Expect(!c.Compile().empty(), reason, "겹침 픽스처는 컴파일 오류여야 한다") &&
           apart("K = 1", "K = 2", "상속에서 겹친 상수는 묶지 않는다") &&
           apart("Ready; public int", "Ready; override float", "겹친 시그널은 묶지 않는다") &&
           apart("n = 1;", "n = 1.0", "타입이 다른 필드는 묶지 않는다");
}

// hover 가 컴파일된 값을 보인다: 식·다른 상수로 정한 상수(private 상수, enum 상수 포함)의 값, 상수 배열의 원소, 조상 코드에서 본
// 필드의 스크립트(담은 스크립트와 자손)마다 초기값. 리터럴 하나인 상수는 값 줄을 붙이지 않는다.
// 기대 값은 같은 파일 묶음을 컴파일한 모듈에서 읽는다
constexpr std::string_view kCompiledBase = R"(enum Mode { Calm, Angry }
const int BASE = 3;
const int SPEED = BASE * 2;
const int PLAIN = 7;
const float RATE = 1;
const Mode FIRST = Mode.Angry;
const Mode START = FIRST;
const int[] TABLE = { BASE, BASE + 1 };
private const int HIDDEN = BASE + 10;
script Mob {
    public int stun = 2;
    public int hp = BASE * 4;
    initial state Idle { enter { float r = RATE; stun = SPEED + HIDDEN + TABLE[0] + hp + PLAIN; if (START == Mode.Calm) { go Idle; } } }
}
script Boss : Mob {
    override int stun = 4;
}
script Elite : Boss {
}
)";
bool RunLspHoverCompiledValuesTest(std::string& reason) {
    ProjectFixture fx({{"base.loom", std::string(kCompiledBase)}});
    std::vector<loom::SourceUnit> units;
    for (const Project::FileInput& f : fx.inputs) {
        units.push_back({f.path, f.text, f.layer});
    }
    loom::StringPool strings;
    loom::CompileOptions options;
    options.exportPrivateConstants = true;
    loom::CompileResult compiled = loom::CompileUnits(units, strings, fx.host, options);
    if (!compiled.module) {
        reason = "값 픽스처가 컴파일되어야 한다: " + (compiled.diagnostics.empty() ? "" : compiled.diagnostics.front().message);
        return false;
    }
    const loom::Module& m = *compiled.module;
    auto constant = [&](const std::string& name) {
        const loom::ConstantInfo* c = m.FindConstant(name);
        return c ? loom::Repr(c->value, strings) : std::string("(모듈에 없음)");
    };
    auto field = [&](std::string_view script, std::string_view name) {
        const int s = m.FindScript(script);
        const int f = s >= 0 ? m.scripts[static_cast<size_t>(s)].FindField(name) : -1;
        return f >= 0 ? loom::Repr(m.scripts[static_cast<size_t>(s)].fields[static_cast<size_t>(f)].initial, strings)
                      : std::string("(모듈에 없음)");
    };
    std::string table = "{ ";
    if (const loom::ConstantInfo* c = m.FindConstant("TABLE"); c && m.ArrayOf(*c)) {
        for (size_t i = 0; i < m.ArrayOf(*c)->elements.size(); i++) {
            table += (i > 0 ? ", " : "") + loom::Repr(m.ArrayOf(*c)->elements[i], strings);
        }
    }
    table += " }";
    const std::string& text = fx.project.File(0).text;
    const size_t enter = text.find("enter {");
    auto hover = [&](std::string_view needle) {
        const size_t at = text.find(needle, enter);
        std::optional<loom::lsp::HoverResult> h = fx.project.Hover(0, fx.project.PositionOf(0, at + 1));
        return h ? h->markdown : std::string();
    };
    auto has = [](const std::string& md, const std::string& part) { return md.find(part) != std::string::npos; };
    const std::string speed = hover("SPEED");
    const std::string hidden = hover("HIDDEN");
    const std::string start = hover("START");
    const std::string tableMd = hover("TABLE");
    const std::string stun = hover("stun");
    const std::string hp = hover("hp");
    const std::string plain = hover("PLAIN");
    const std::string rate = hover("RATE");
    const std::string hiddenName = std::string(loom::kPrivateSymbolPrefix) + "0#HIDDEN";
    return Expect(has(speed, "값: `" + constant("SPEED") + "`"), reason, "식으로 정한 SPEED: " + speed) &&
           Expect(has(hidden, "값: `" + constant(hiddenName) + "`"), reason, "private 상수의 값: " + hidden) &&
           Expect(has(start, "값: `Mode.Angry`"), reason, "다른 상수로 정한 enum 상수는 멤버 이름: " + start) &&
           Expect(has(tableMd, "값: `" + table + "`"), reason, "상수 배열의 원소: " + tableMd) &&
           Expect(has(stun, "초기값: Mob `" + field("Mob", "stun") + "` · Boss `" + field("Boss", "stun") + "` · Elite `" +
                                field("Elite", "stun") + "`"),
                  reason, "조상 코드의 필드는 자손이 바꾼 초기값을 스크립트마다 보인다: " + stun) &&
           Expect(has(hp, "초기값: Mob `" + field("Mob", "hp") + "`"), reason, "식으로 정한 필드의 초기값: " + hp) &&
           Expect(!has(plain, "값: ") && !has(rate, "값: "), reason,
                  "리터럴 하나인 상수는 값 표시가 원문과 달라도(float 1 → 1.0) 값 줄이 없다: " + plain + rate);
}

// public 을 적지 않은 스크립트 멤버는 private 라 선언한 스크립트 본문에서만 보인다. 자손이 같은 이름으로 선언한 멤버와 묶지 않고
// (참조·이름 바꾸기), 자손 코드의 완성·이름 찾기에는 조상의 private 멤버가 없다. hover 는 선언(공용이면 public)과 컴파일된 값을 보인다
constexpr std::string_view kPrivateMembers = R"(script Mob {
    const int LIMIT = 2 + 1;
    int _count = LIMIT - 1;
    signal Ready;
    void Step() { _count += 1; }
    initial state Run { enter { Step(); emit Ready; print(_count + LIMIT); } }
}
script Slime : Mob {
    public int _count = 100;
    public signal Go;
    public void Step() { _count -= 1; }
    on Poke { Step(); emit Go; print(_count); }
}
)";
bool RunLspPrivateMemberTest(std::string& reason) {
    ProjectFixture fx({{"mob.loom", std::string(kPrivateMembers)}});
    if (std::vector<loom::Diagnostic> d = fx.project.Compile(); !d.empty()) {
        reason = "private 멤버 픽스처가 컴파일되어야 한다: " + d.front().message;
        return false;
    }
    const Project& p = fx.project;
    std::vector<loom::SourceUnit> units = {{fx.inputs[0].path, fx.inputs[0].text, 0}};
    loom::StringPool strings;
    loom::CompileOptions options;
    options.exportPrivateConstants = true;
    loom::CompileResult compiled = loom::CompileUnits(units, strings, fx.host, options);
    if (!compiled.module) {
        reason = "private 멤버 픽스처를 모듈로 컴파일하지 못했다";
        return false;
    }
    const loom::Module& m = *compiled.module;
    const loom::ScriptInfo& mobInfo = m.scripts[static_cast<size_t>(m.FindScript("Mob"))];
    const loom::ConstantInfo* limit = mobInfo.FindConstant(loom::PrivateMemberName("Mob", "LIMIT"));
    const int countField = mobInfo.FindField(loom::PrivateMemberName("Mob", "_count"));
    if (!limit || countField < 0) {
        reason = "모듈에 Mob 의 private 멤버가 내부 이름으로 없다";
        return false;
    }
    const std::string countInitial = loom::Repr(mobInfo.fields[static_cast<size_t>(countField)].initial, strings);

    const std::string& text = p.File(0).text;
    auto hover = [&](std::string_view needle, std::string_view after) {
        const size_t at = text.find(needle, text.find(after));
        std::optional<loom::lsp::HoverResult> h = p.Hover(0, p.PositionOf(0, at + 1));
        return h ? h->markdown : std::string();
    };
    auto has = [](const std::string& md, std::string_view part) { return md.find(part) != std::string::npos; };
    const std::string countMd = hover("_count + LIMIT", "enter");
    const std::string limitMd = hover("LIMIT);", "enter");
    const std::string stepMd = hover("Step();", "enter");
    const std::string readyMd = hover("Ready;", "enter");
    const std::string slimeCountMd = hover("_count); }", "on Poke");
    const std::string slimeStepMd = hover("Step(); emit Go", "on Poke");
    if (!Expect(has(countMd, "int _count") && !has(countMd, "public") && has(countMd, "스크립트 Mob 의 필드") &&
                    has(countMd, "Mob `" + countInitial + "` · Slime `" + countInitial + "`"),
                reason, "private 필드 hover(선언·스크립트마다 초기값): " + countMd) ||
        !Expect(has(limitMd, "const int LIMIT") && !has(limitMd, "public") &&
                    has(limitMd, "값: `" + loom::Repr(limit->value, strings) + "`"),
                reason, "private 상수 hover(선언·컴파일된 값): " + limitMd) ||
        !Expect(has(stepMd, "void Step()") && has(readyMd, "signal Ready") && !has(stepMd, "public") &&
                    !has(readyMd, "public"),
                reason, "private 함수·시그널 hover: " + stepMd + readyMd) ||
        !Expect(has(slimeCountMd, "public int _count") && has(slimeCountMd, "스크립트 Slime 의 공용 필드") &&
                    has(slimeStepMd, "public void Step()") && has(slimeStepMd, "공용 함수"),
                reason, "공용 멤버 hover 는 public 을 보인다: " + slimeCountMd + slimeStepMd)) {
        return false;
    }

    // 조상 코드는 자기 private 멤버를, 자손 코드는 자손 멤버를 가리킨다
    const int countMob = fx.SymbolAt(0, "_count = LIMIT");
    const int countSlime = fx.SymbolAt(0, "_count = 100");
    const int stepMob = fx.SymbolAt(0, "Step() { _count += 1");
    const int stepSlime = fx.SymbolAt(0, "Step() { _count -= 1");
    if (!Expect(countMob >= 0 && countSlime >= 0 && stepMob >= 0 && stepSlime >= 0, reason, "멤버 선언을 못 찾았다") ||
        !Expect(fx.SymbolAt(0, "_count + LIMIT") == countMob && fx.SymbolAt(0, "Step(); emit Ready") == stepMob, reason,
                "Mob 코드는 자기 private 멤버를 가리킨다") ||
        !Expect(fx.SymbolAt(0, "_count); }") == countSlime && fx.SymbolAt(0, "Step(); emit Go") == stepSlime &&
                    fx.SymbolAt(0, "_count -= 1") == countSlime,
                reason, "Slime 코드는 Slime 의 멤버를 가리킨다")) {
        return false;
    }
    auto apart = [&](int a, int b, std::string_view what) {
        return Expect(!HasDeclarationOf(p, p.References(a, true), b) && !HasDeclarationOf(p, p.References(b, true), a),
                      reason, what);
    };
    if (!apart(countMob, countSlime, "조상 private 필드와 자손의 같은 이름 필드는 묶지 않는다") ||
        !apart(stepMob, stepSlime, "조상 private 함수와 자손의 같은 이름 함수는 묶지 않는다") ||
        !Expect(fx.Renamed(countMob, "tally")[0].text.find("int _count = 100") != std::string::npos &&
                    fx.Renamed(stepSlime, "Walk")[0].text.find("void Step() { _count += 1; }") != std::string::npos,
                reason, "이름 바꾸기가 조상 private·자손 멤버를 함께 바꾸지 않는다") ||
        !fx.RenameCompiles(countMob, "tally", reason) || !fx.RenameCompiles(stepSlime, "Walk", reason)) {
        return false;
    }

    // 완성: Mob 본문에는 private 멤버가, Slime 본문에는 없다(자기 멤버만)
    auto labels = [&](const Project& project, std::string_view needle) {
        const std::string& t = project.File(0).text;
        std::vector<std::string> out;
        for (const CompletionItem& item : project.Complete(0, project.PositionOf(0, t.find(needle)))) {
            out.push_back(item.label);
        }
        return out;
    };
    const std::vector<std::string> inMob = labels(p, "print(_count + LIMIT)");
    const std::vector<std::string> inSlime = labels(p, "print(_count); }");
    std::string emitText(kPrivateMembers);
    emitText.replace(emitText.find("emit Go;"), 8, "emit ");
    ProjectFixture emitFx({{"mob.loom", emitText}});
    const std::string& et = emitFx.project.File(0).text;
    std::vector<std::string> emitItems;
    for (const CompletionItem& item : emitFx.project.Complete(0, emitFx.project.PositionOf(0, et.find("emit ", et.find("on Poke")) + 5))) {
        emitItems.push_back(item.label);
    }
    if (!Expect(Has(inMob, "LIMIT") && Has(inMob, "Step") && Has(inMob, "_count") && Has(inMob, "Ready"), reason,
                "Mob 본문 완성에 private 멤버가 있다") ||
        !Expect(!Has(inSlime, "LIMIT") && !Has(inSlime, "Ready") && Has(inSlime, "_count") && Has(inSlime, "Step"), reason,
                "Slime 본문 완성에 Mob 의 private 멤버가 없다") ||
        !Expect(Has(emitItems, "Go") && !Has(emitItems, "Ready"), reason, "Slime 의 emit 뒤에 Mob 의 private 시그널이 없다")) {
        return false;
    }

    // 자손 코드에서 조상 private 이름은 모르는 이름이다
    std::string peekText(kPrivateMembers);
    peekText.replace(peekText.find("print(_count); }"), 16, "print(LIMIT); }");
    ProjectFixture peek({{"mob.loom", peekText}});
    if (!Expect(!peek.project.Compile().empty(), reason, "자손이 조상 private 상수를 쓰면 컴파일 오류다") ||
        !Expect(peek.SymbolAt(0, "print(LIMIT)", 7) < 0, reason, "자손 코드의 조상 private 이름은 선언을 가리키지 않는다")) {
        return false;
    }

    // 자손이 조상 private 함수와 같은 이름의 필드를 두어도 조상 코드의 호출은 조상 함수, 자손 코드의 이름은 자손 필드다
    ProjectFixture kinds({{"walker.loom", R"(script Walker {
    bool Blocked() { return false; }
    initial state Patrol { update { if (Blocked()) { print(1); } } }
}
script EliteWalker : Walker {
    public int Blocked = 3;
    on Poke { print(Blocked); }
}
)"}});
    std::vector<loom::Diagnostic> kindsDiagnostics = kinds.project.Compile();
    const int blockedFn = kinds.SymbolAt(0, "Blocked() {");
    const int blockedField = kinds.SymbolAt(0, "Blocked = 3");
    return Expect(kindsDiagnostics.empty(), reason,
                  "조상 private 함수와 자손 필드의 이름이 같아도 컴파일되어야 한다: " +
                      (kindsDiagnostics.empty() ? std::string() : kindsDiagnostics.front().message)) &&
           Expect(blockedFn >= 0 && blockedField >= 0 && blockedFn != blockedField &&
                      kinds.SymbolAt(0, "Blocked())") == blockedFn && kinds.SymbolAt(0, "Blocked); }") == blockedField,
                  reason, "조상 코드는 자기 private 함수를, 자손 코드는 자손 필드를 가리킨다");
}

// public·override: 키워드 hover, 선언 hover 의 수식어, 멤버 자리의 키워드 완성을 본다. override 뒤 완성은 조상이 내주는 자리(공용 필드·
// 공용 함수·상태·스크립트 바로 아래 on·update)를 선언째 내고, 이미 바꾼 자리와 private 멤버·상수는 내지 않는다
constexpr std::string_view kOverrideMembers = R"(script Mob {
    public int stun = 2;
    public int armor = 1;
    int _count = 0;
    public const int LIMIT = 3;
    public void Cry(int loud) { _count += loud; }
    void Step() { }
    on Hit(int damage) { stun -= damage; }
    on Poke { }
    update { }
    initial state Chase { }
    state Stagger { enter { Cry(1); go Chase; } }
}
script Slime : Mob {
    override int stun = 4;
    override on Hit(int damage) { stun -= damage * 2; }
    override state Chase { }
    override 
}
)";
bool RunLspOverrideTest(std::string& reason) {
    ProjectFixture fx({{"mob.loom", std::string(kOverrideMembers)}});
    const Project& p = fx.project;
    const std::string& text = p.File(0).text;
    auto has = [](const std::string& md, std::string_view part) { return md.find(part) != std::string::npos; };
    auto hoverAt = [&](size_t offset) {
        std::optional<loom::lsp::HoverResult> h = p.Hover(0, p.PositionOf(0, offset));
        return h ? h->markdown : std::string();
    };
    const size_t slime = text.find("script Slime");
    const std::string publicMd = hoverAt(text.find("public") + 1);
    const std::string overrideMd = hoverAt(text.find("override") + 1);
    const std::string stunMd = hoverAt(text.find("stun = 4") + 1);
    const std::string armorMd = hoverAt(text.find("armor = 1") + 1);
    const std::string countMd = hoverAt(text.find("_count = 0") + 1);
    const std::string chaseMd = hoverAt(text.find("Chase", slime) + 1);
    if (!Expect(has(publicMd, "공용") && has(overrideMd, "조상"), reason, "public·override 키워드 hover: " + publicMd + overrideMd) ||
        !Expect(has(stunMd, "override int stun") && has(stunMd, "스크립트 Slime 의 공용 필드"), reason,
                "override 필드 hover: " + stunMd) ||
        !Expect(has(armorMd, "public int armor") && has(countMd, "int _count") && !has(countMd, "public"), reason,
                "public·private 필드 hover: " + armorMd + countMd) ||
        !Expect(has(chaseMd, "override state Chase"), reason, "override 상태 hover: " + chaseMd)) {
        return false;
    }

    auto labels = [&](const std::string& source, std::string_view needle) {
        ProjectFixture edited({{"mob.loom", source}});
        const std::string& t = edited.project.File(0).text;
        std::vector<std::string> out;
        const size_t at = t.find(needle, t.find("script Slime")) + needle.size();
        for (const CompletionItem& item : edited.project.Complete(0, edited.project.PositionOf(0, at))) {
            out.push_back(item.label);
        }
        return out;
    };
    auto edited = [&](std::string_view tail) {
        std::string source(kOverrideMembers);
        source.replace(source.rfind("override "), 9, tail);
        return source;
    };
    const std::vector<std::string> slots = labels(std::string(kOverrideMembers), "{ }\n    override ");
    const std::vector<std::string> states = labels(edited("override state "), "override state ");
    const std::vector<std::string> initialStates = labels(edited("override initial state "), "override initial state ");
    const std::vector<std::string> events = labels(edited("override on "), "override on ");
    const std::vector<std::string> members = labels(edited(""), "{ }\n    ");
    return Expect(Has(slots, "int armor") && Has(slots, "void Cry(int loud)") && Has(slots, "state Stagger") &&
                      Has(slots, "on Poke") && Has(slots, "update") && Has(slots, "state") && Has(slots, "int"),
                  reason, "override 뒤 완성에 조상의 바꿀 수 있는 자리와 키워드가 있다") &&
           Expect(!Has(slots, "int stun") && !Has(slots, "state Chase") && !Has(slots, "on Hit(int damage)") &&
                      !Has(slots, "int _count") && !Has(slots, "void Step()") && !Has(slots, "LIMIT") && !Has(slots, "signal"),
                  reason, "override 뒤 완성에 이미 바꾼 자리·private 멤버·상수가 없다") &&
           Expect(Has(states, "Stagger") && !Has(states, "Chase") && Has(initialStates, "Stagger"), reason,
                  "override state 뒤 완성은 아직 바꾸지 않은 조상의 상태다") &&
           Expect(Has(events, "Poke") && !Has(events, "Hit"), reason, "override on 뒤 완성은 아직 바꾸지 않은 조상의 on 이벤트다") &&
           Expect(Has(members, "public") && Has(members, "private") && Has(members, "override"), reason,
                  "스크립트 멤버 자리의 키워드 완성에 public·private·override 가 있다");
}

}  // namespace

void RunLspTests(int& passed, int& failed) {
    RunTest("Lsp/definition", RunLspDefinitionTest, passed, failed);
    RunTest("Lsp/hover", RunLspHoverTest, passed, failed);
    RunTest("Lsp/completion_members", RunLspCompletionMembersTest, passed, failed);
    RunTest("Lsp/completion_context", RunLspCompletionContextTest, passed, failed);
    RunTest("Lsp/table_ref", RunLspTableRefTest, passed, failed);
    RunTest("Lsp/signature", RunLspSignatureTest, passed, failed);
    RunTest("Lsp/references_rename", RunLspReferencesRenameTest, passed, failed);
    RunTest("Lsp/outline_semantic", RunLspOutlineSemanticTest, passed, failed);
    RunTest("Lsp/server_round_trip", RunLspServerRoundTripTest, passed, failed);
    RunTest("Lsp/mod_project", RunLspModProjectTest, passed, failed);
    RunTest("Lsp/mod_rename", RunLspModRenameTest, passed, failed);
    RunTest("Lsp/mod_case", RunLspModCaseTest, passed, failed);
    RunTest("Lsp/manifest_tick_rate", RunLspManifestTickRateTest, passed, failed);
    RunTest("Lsp/manifest_host_source", RunLspManifestHostSourceTest, passed, failed);
    RunTest("Lsp/host_enum_type", RunLspHostEnumTypeTest, passed, failed);
    RunTest("Lsp/edge_cases", RunLspEdgeCasesTest, passed, failed);
    RunTest("Lsp/bom_position", RunLspBomPositionTest, passed, failed);
    RunTest("Lsp/skip_dirs", RunLspSkipDirsTest, passed, failed);
    RunTest("Lsp/namespace_private", RunLspNamespacePrivateTest, passed, failed);
    RunTest("Lsp/private_member", RunLspPrivateMemberTest, passed, failed);
    RunTest("Lsp/override", RunLspOverrideTest, passed, failed);
    RunTest("Lsp/rename_keyword", RunLspRenameKeywordTest, passed, failed);
    RunTest("Lsp/namespace_receiver", RunLspNamespaceReceiverTest, passed, failed);
    RunTest("Lsp/member_slot_group", RunLspMemberSlotGroupTest, passed, failed);
    RunTest("Lsp/hover_compiled_values", RunLspHoverCompiledValuesTest, passed, failed);
}
