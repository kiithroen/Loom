#pragma once

// Loom 언어 서버의 분석 계층. 프로젝트(함께 컴파일하는 .loom 파일 묶음과 호스트)를 읽어 선언을 모으고,
// 파일마다 이름 토큰이 가리키는 선언을 묶는다(Docs/editor.md). LSP 형식은 모르고 줄·칸은 토큰과 같이 1부터 세는 코드 포인트 단위다.
// 실제 렉서·파서를 그대로 쓰므로 문법은 컴파일러와 같고, 타입은 표시와 멤버 완성을 위한 근사다(검사는 컴파일러가 한다)

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Compiler.h"
#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Token.h"

namespace loom::lsp {

struct Position {
    int line = 0;    // 1 부터
    int column = 0;  // 1 부터, 코드 포인트 단위
    auto operator<=>(const Position&) const = default;
};

// [start, end) 범위
struct Range {
    Position start;
    Position end;
    bool Contains(Position p) const { return start <= p && p < end; }
};

enum class TypeKind : uint8_t {
    Unknown, Void, Nil, Bool, Int, Float, String, Object, Vec2, Vec3, Vec4, Quat, Color, Any,
    Record,         // 레코드 값(name 은 레코드 이름)
    Enum,           // enum 값(name 은 enum 이름)
    EnumName,       // enum 이름 자체. 점 뒤에 멤버가 온다
    NamespaceName,  // 네임스페이스 이름 자체. 점 뒤에 그 네임스페이스의 공용 선언이 온다
    ConstArray,     // 상수 배열 이름과 그것을 가리키는 표 참조(int[] 변수·인자·반환값). 첨자와 .Length 만 된다(element·name 이 원소 타입)
};

struct TypeRef {
    TypeKind kind = TypeKind::Unknown;
    std::string name;
    TypeKind element = TypeKind::Unknown;
    int symbol = -1;          // Record·Enum·EnumName·NamespaceName·배열 원소 타입이 가리키는 심볼 번호
    std::string qualifier;    // 한정 타입(Ns.Type)의 네임스페이스 이름
};

// 사람이 읽는 타입 이름(int, vec2, Wave, Wave[] …). 모르면 "?"
std::string TypeName(const TypeRef& type);

enum class SymbolKind : uint8_t {
    Namespace,
    Script, State, Signal, Field, Function, Method, Handler, Param, Local, Const, ConstArray,
    Enum, EnumMember, Record, RecordField, Event,
    HostFunction, HostProperty, HostEnum, HostEnumMember,
    Builtin,      // TickRate, Seconds, 상수 배열의 Length
    ValueMember,  // vec2.x 같은 값 타입 성분
};

// 선언 하나. 프로젝트 파일 안의 선언은 file 이 0 이상이고, 호스트·내장·이벤트는 -1 이다
struct Symbol {
    SymbolKind kind{};
    std::string name;
    int file = -1;
    Position pos;      // 이름 토큰 자리
    int length = 0;    // 이름 글자 수
    Range extent;      // 선언 전체(개요의 범위). 모르면 이름 범위
    TypeRef type;      // 값 타입. 함수·메서드·호스트 함수는 반환 타입
    std::vector<TypeRef> paramTypes;    // 함수·메서드·핸들러·호스트 함수의 인자. 호스트 object 멤버는 받는 쪽(object)을 뺀다
    std::vector<std::string> paramNames;  // 함수 인자 이름(스크립트·호스트 공통)
    int parent = -1;   // 담은 선언: 스크립트·상태·enum·record·함수·핸들러
    const HostFunction* host = nullptr;
    bool variadic = false;
    bool waits = false;
    bool initial = false;       // initial state
    bool objectMember = false;  // object 핸들의 멤버(호스트)
    bool inferred = false;      // var 로 선언해 타입을 초기값에서 짐작했다
    bool hasValue = false;      // enum 멤버 값을 안다
    int64_t value = 0;
    int formatParam = -1;
    std::string valueText;      // 상수·필드 초기값 원문, 상수 배열은 원소 수
    std::string doc;            // 선언 바로 위(또는 같은 줄 끝)의 // 주석
    std::string ns;             // 소속 네임스페이스(전역·비공개면 비어 있다)
    bool isPrivate = false;     // 파일 비공개(private) 맨 바깥 선언
    bool isOverride = false;    // 상위 레이어 덮어쓰기(override) 맨 바깥 선언
};

// 이름 토큰 하나가 가리키는 선언
struct Occurrence {
    Position pos;
    int length = 0;
    int symbol = -1;
    bool declaration = false;
};

enum class ScopeKind : uint8_t { File, Script, State, Body, Block };

// 이름이 보이는 범위 하나. locals 는 선언 순서다(Body 는 인자 먼저)
struct Scope {
    Range range;
    ScopeKind kind = ScopeKind::Block;
    int owner = -1;  // Script·State 는 그 선언, Body 는 함수·핸들러 선언
    std::vector<int> locals;
};

struct SourceFile {
    std::string path;
    std::string text;
    int layer = 0;
    std::string ns;             // 파일 맨 앞의 namespace 이름(없으면 비어 있다)
    std::vector<Token> tokens;  // text 를 가리킨다. 마지막은 Eof
    std::vector<StmtPtr> ast;
    std::vector<size_t> lineStarts;   // 줄마다 시작 바이트
    std::vector<int> match;           // 괄호 토큰의 짝 토큰 번호(짝이 없으면 -1)
    std::vector<Occurrence> occurrences;  // 자리 순서
    std::vector<Scope> scopes;            // 연 순서(바깥이 먼저)
    std::vector<int> outline;             // 개요의 맨 바깥 선언
    std::vector<int> declared;            // 이 파일에서 선언한 모든 심볼(지역 포함)
};

struct HoverResult {
    std::string markdown;
    Range range;
};

enum class CompletionKind : uint8_t {
    Method, Function, Field, Variable, Class, Property, Enum, Keyword, Snippet, Constant, Struct, Event, EnumMember,
};

struct CompletionItem {
    std::string label;
    CompletionKind kind = CompletionKind::Variable;
    std::string detail;
    std::string documentation;  // 마크다운
    std::string insertText;     // 비면 label
    bool snippet = false;
    bool triggerSignature = false;  // 넣은 뒤 인자 도움말을 띄운다
    std::string sortText;
};

struct SignatureResult {
    std::string label;
    std::vector<std::pair<size_t, size_t>> params;  // label 안의 인자 [시작, 끝) 바이트
    std::string documentation;
    int activeParameter = 0;
};

struct OutlineItem {
    std::string name;
    std::string detail;
    SymbolKind kind{};
    Range range;
    Range selection;
    std::vector<OutlineItem> children;
};

struct SemanticToken {
    Position pos;
    int length = 0;
    int type = 0;
    int modifiers = 0;
};

// SemanticToken::type 과 modifiers 의 번호. 서버가 같은 순서로 범례를 알린다
enum SemanticType : int {
    kSemClass, kSemEnum, kSemStruct, kSemParameter, kSemVariable, kSemProperty, kSemEnumMember, kSemEvent,
    kSemFunction, kSemMethod, kSemType, kSemTypeCount
};
enum SemanticModifier : int {
    kSemDeclaration = 1 << 0,
    kSemReadonly = 1 << 1,
    kSemDefaultLibrary = 1 << 2,
    kSemAsync = 1 << 3,
};

struct SymbolLocation {
    int file = -1;
    Position pos;
    int length = 0;
    bool declaration = false;
};

// 함께 컴파일하는 파일 묶음 하나의 분석 결과. Build 마다 처음부터 다시 만든다(심볼 번호도 바뀐다)
class Project {
public:
    struct FileInput {
        std::string path;
        std::string text;
        int layer = 0;
    };

    // files 순서가 컴파일 순서다. host 는 Project 보다 오래 살아야 한다. tickRate 는 호스트 매니페스트의 틱 레이트로,
    // 진단 컴파일과 TickRate·초 리터럴 설명에 쓴다
    void Build(std::vector<FileInput> files, const Host& host, int tickRate = kDefaultTickRate);

    const Host& GetHost() const { return *host_; }
    int TickRate() const { return tickRate_; }
    int FileCount() const { return static_cast<int>(files_.size()); }
    const SourceFile& File(int index) const { return *files_[index]; }
    int FindFile(std::string_view path) const;  // 없으면 -1
    const Symbol& Sym(int id) const { return symbols_[id]; }
    int SymbolCount() const { return static_cast<int>(symbols_.size()); }

    // 그 자리의 이름이 가리키는 선언. 없으면 -1. range 에 이름 토큰 범위를 넣는다
    int SymbolAt(int file, Position pos, Range* range = nullptr) const;
    // 선언과 쓰인 자리 모두(includeDeclaration 이 거짓이면 선언 자리를 뺀다). 파일 → 자리 순서.
    // 한 이름으로 묶인 선언(NameGroup)의 자리를 함께 돌려준다
    std::vector<SymbolLocation> References(int symbol, bool includeDeclaration) const;
    // symbol 과 한 이름인 선언 전체(뿌리가 먼저). 맨 바깥 override 체인(가장 아래 레이어 선언과 그것을 덮어쓰는 override 선언),
    // 컴파일러가 같은 자리로 겹치는 스크립트 멤버(조상·자손·override script 패치의 필드·함수·상태, 패치의 상수·상수 배열)다
    std::vector<int> NameGroup(int symbol) const;
    // 정의로 이동할 선언. 맨 바깥 override 선언이면 덮어쓰는 가장 아래 레이어 선언, override script 패치의 멤버면 그 패치가
    // 덮어쓰는 패치 밖의 멤버, 아니면 symbol 그대로다(자손 스크립트의 멤버는 그 스크립트에서 실제로 부르는 선언이라 그대로 둔다)
    int DefinitionOf(int symbol) const;
    // 그 이름으로 실제로 컴파일되는 선언. 맨 바깥 함수·상수·상수 배열은 가장 높은 레이어의 override 선언, 스크립트 멤버는 그
    // 스크립트의 override script 패치가 같은 자리에 다시 선언한 가장 높은 레이어 멤버다. 덮어쓴 것이 없거나 script 면 symbol 그대로다
    int EffectiveOf(int symbol) const;
    // 이름을 바꿀 수 있는 선언인가(프로젝트 안에 선언이 있는 것)
    bool CanRename(int symbol) const;

    std::optional<HoverResult> Hover(int file, Position pos) const;
    std::vector<CompletionItem> Complete(int file, Position pos) const;
    std::optional<SignatureResult> Signature(int file, Position pos) const;
    std::vector<OutlineItem> Outline(int file) const;
    std::vector<SemanticToken> SemanticTokens(int file) const;
    // 이름에 query 가 (대소문자 무시) 들어가는 프로젝트 선언. 지역·인자·핸들러는 뺀다
    std::vector<int> FindSymbols(std::string_view query) const;

    // 실제 컴파일러로 모든 파일을 Build 에 준 틱 레이트로 컴파일해 진단을 돌려준다. Diagnostic::file 은 FileInput::path 다
    std::vector<Diagnostic> Compile() const;
    // 그 컴파일 결과. 처음 부를 때 한 번 컴파일해 다음 Build 까지 둔다(진단과 hover 의 값이 함께 쓴다). 오류가 있으면 module 이 비었다
    struct Compiled {
        StringPool strings;
        CompileResult result;
    };
    const Compiled& CompiledResult() const;

    // 한 줄 선언 모양(hover 의 첫 줄, 완성 항목의 detail)
    std::string Declaration(int symbol) const;
    // 선언의 출처 설명("스크립트 Walker 의 필드", "호스트 함수 · 멈출 수 있다" …)
    std::string Origin(int symbol) const;

    // 프로젝트 밖에서 찾은 설명을 붙인다(서버가 호스트 함수의 C++ 등록 자리 주석을 넣는다). 다음 Build 에서 사라진다
    void SetDoc(int symbol, std::string doc) { symbols_[static_cast<size_t>(symbol)].doc = std::move(doc); }

    // 바이트 위치 ↔ 자리
    Position PositionOf(int file, size_t offset) const;
    size_t OffsetOf(int file, Position pos) const;

private:
    friend class Binder;
    friend class Features;

    const Host* host_ = nullptr;
    int tickRate_ = kDefaultTickRate;
    std::vector<std::unique_ptr<SourceFile>> files_;
    mutable std::unique_ptr<Compiled> compiled_;  // CompiledResult 가 채우고 Build 가 비운다
    std::vector<Symbol> symbols_;

    std::map<std::string, int, std::less<>> globals_;      // 전역 맨 바깥 함수·상수·상수 배열·enum·record·스크립트
    std::map<std::string, std::map<std::string, int, std::less<>>, std::less<>> nsGlobals_;  // 네임스페이스별 공용 선언
    std::map<int, std::map<std::string, int, std::less<>>> filePrivates_;                     // 파일별 private 선언
    std::map<std::string, int, std::less<>> namespaces_;                                      // 네임스페이스 이름 → 심볼
    std::map<int, int> overrideTarget_;                // override 선언 → 덮어쓰는 가장 아래 레이어 선언(뿌리). 컴파일러가 덮어쓰는 것만 잇는다
    std::map<int, std::vector<int>> overrides_;        // 뿌리 → 그것을 덮어쓰는 override 선언(레이어 오름차순)
    std::map<int, int> slotBase_;                      // 스크립트 멤버 → 같은 자리에서 그것이 덮어쓰는 앞 층의 멤버(조상 또는 앞 패치)
    std::map<int, std::vector<int>> slotGroups_;       // 같은 자리 묶음의 맨 위 멤버 → 그 아래 멤버 전체
    std::map<int, int> patchedBy_;                     // 스크립트 멤버 → 같은 스크립트의 override script 패치가 그 자리에 다시 선언한 멤버
    std::map<std::string, int, std::less<>> hostGlobal_;   // object 멤버가 아닌 호스트 함수·속성·enum
    std::map<std::string, int, std::less<>> hostObject_;   // object 멤버
    std::map<std::string, int, std::less<>> builtins_;     // TickRate, Seconds
    std::map<std::string, int, std::less<>> events_;
    std::map<int, std::map<std::string, int, std::less<>>> members_;  // 스크립트·enum·record·호스트 enum → 멤버
    std::map<int, std::map<std::string, int, std::less<>>> states_;   // 스크립트 → 상태
    std::map<int, int> scriptBase_;                                    // 스크립트 → 조상 스크립트
    std::map<TypeKind, std::vector<int>> valueMembers_;                // vec2 → x, y …
    int lengthSymbol_ = -1;
};

}  // namespace loom::lsp
