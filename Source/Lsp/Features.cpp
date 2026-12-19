// 분석 결과를 편집기 기능으로 바꾼다: 선언 모양·출처 글, 호버, 완성, 인자 도움말, 개요, 시맨틱 토큰.
// 묶기(Binder)가 남긴 자리 표(occurrences)와 범위 표(scopes)를 읽고, 입력 중이라 파서가 버린 문장은 토큰을 보고 판단한다

#include <algorithm>
#include <cmath>
#include <set>

#include "Loom/Lexer.h"
#include "Lsp/Analysis.h"
#include "Lsp/Binder.h"

namespace loom::lsp {

namespace {


bool IsKeyword(TokenKind kind) {
    return kind >= TokenKind::KwNamespace && kind <= TokenKind::KwSelf;
}

bool IsTypeKeyword(TokenKind kind) {
    switch (kind) {
        case TokenKind::KwInt:
        case TokenKind::KwFloat:
        case TokenKind::KwBool:
        case TokenKind::KwString:
        case TokenKind::KwObject:
        case TokenKind::KwVec2:
        case TokenKind::KwVec3:
        case TokenKind::KwVec4:
        case TokenKind::KwQuat:
        case TokenKind::KwColor:
        case TokenKind::KwVoid:
        case TokenKind::KwVar: return true;
        default: return false;
    }
}

bool IsCallable(const Symbol& s) {
    switch (s.kind) {
        case SymbolKind::Function:
        case SymbolKind::Method:
        case SymbolKind::HostFunction: return true;
        case SymbolKind::Builtin: return !s.paramTypes.empty();
        default: return false;
    }
}

std::string ScriptName(const Project& p, int id) {
    return id >= 0 ? p.Sym(id).name : std::string();
}

// 키워드 호버 글(Docs/language.md 의 요약)
const char* KeywordDoc(TokenKind kind) {
    switch (kind) {
        case TokenKind::KwNamespace: return "파일 단위 네임스페이스 선언. 파일 맨 앞에서 한 번 선언하며, 이 파일의 공용 선언을 `이름.심볼` 로 격리한다.";
        case TokenKind::KwPrivate: return "비공개 선언. 맨 바깥 선언은 이 파일 안에서만 보이고 다른 파일의 같은 이름과 따로 있다. 스크립트의 필드·함수·상수·시그널은 적지 않아도 비공개라 그 스크립트 본문에서만 보인다(자손과 호스트에게 보이지 않는다).";
        case TokenKind::KwPublic: return "공용 선언. 스크립트의 필드·함수·상수·시그널에 붙이면 자손이 보고 `override` 로 바꿀 수 있고, 호스트가 이름으로 찾는다. 맨 바깥 선언은 적지 않아도 공용(전역)이다.";
        case TokenKind::KwOverride: return "조상의 자리를 바꾸는 선언에 붙인다. 공용 필드(초기값)·공용 함수·상태·스크립트 바로 아래의 `on`·`update` 가 자리다. 조상에 그 자리가 없으면 오류이고, 자리를 `override` 없이 다시 선언해도 오류다. 처음 상태는 `override initial state 이름` 순서로 적는다.";
        case TokenKind::KwScript: return "게임 오브젝트 하나에 붙는 단위. 변수·상태·함수를 가진다. `script 이름 : 조상` 으로 상속한다.";
        case TokenKind::KwState: return "상태. 한 번에 하나만 활성이고 핸들러 블록을 가진다. 식에서는 `state == 이름` 으로 지금 상태를 본다.";
        case TokenKind::KwInitial: return "스크립트가 시작할 상태에 붙인다.";
        case TokenKind::KwEnter: return "상태에 들어올 때 도는 핸들러.";
        case TokenKind::KwUpdate: return "매 틱 처음부터 끝까지 한 번에 도는 핸들러. 멈출 수 없고 `go` 는 할 수 있다.";
        case TokenKind::KwExit: return "상태를 나갈 때 도는 핸들러. 멈출 수도 `go` 할 수도 없다.";
        case TokenKind::KwOn: return "이벤트를 받을 때 도는 핸들러. 같은 이벤트가 다시 오면 처음부터 다시 돈다.";
        case TokenKind::KwIgnore: return "스크립트 바로 아래(조상 포함)의 `on` 핸들러를 이 상태에서 막는다. 그런 `on` 이 없는 이벤트는 무시할 수 없다.";
        case TokenKind::KwTrack: return "핸들러 안에서 나란히 도는 코루틴. 뒤의 문장은 앞선 트랙이 모두 끝난 뒤에 돈다.";
        case TokenKind::KwSignal: return "트랙끼리 맞추는 표시. `emit` 으로 켜고 `wait` 로 기다린다. 상태를 나갈 때까지 켜진 채 남는다.";
        case TokenKind::KwEmit: return "시그널을 켠다.";
        case TokenKind::KwWait: return "트랙을 멈춘다. `wait n`(틱), `wait until 조건`, `wait n until 조건`(조건으로 풀리면 true), `wait 시그널`.";
        case TokenKind::KwUntil: return "조건이 참이 될 때까지 기다린다. 조건은 멈출 수 없다.";
        case TokenKind::KwWatch: return "`watch (조건) { … } else …`. 블록을 돌리다 조건이 참이 되면 그 자리에서 끊고 `else` 를 돈다.";
        case TokenKind::KwDefer: return "둘러싼 블록을 나갈 때(끊길 때 포함) 안쪽 것부터 돈다. 멈출 수도 `go` 할 수도 없다.";
        case TokenKind::KwGo: return "다른 상태로 간다. 지금 상태의 핸들러와 트랙을 끊고 `exit` → 새 상태의 `enter` 순서로 돈다.";
        case TokenKind::KwConst: return "컴파일 타임 상수. 계산되어 쓰인 자리에 인라인된다. 맨 바깥·스크립트 상수는 호스트가 모듈에서 이름으로 읽는다.";
        case TokenKind::KwVar: return "초기값의 타입으로 정해지는 지역 변수.";
        case TokenKind::KwEnum: return "맨 바깥 열거형. 멤버는 컴파일 타임 int 상수다.";
        case TokenKind::KwRecord: return "맨 바깥 레코드 타입. 상수 레코드·상수 레코드 배열로 쓴다.";
        case TokenKind::KwSelf: return "스크립트가 붙은 오브젝트의 핸들(object).";
        default: return nullptr;
    }
}

CompletionKind CompletionKindOf(const Symbol& s) {
    switch (s.kind) {
        case SymbolKind::Namespace: return CompletionKind::Class;
        case SymbolKind::Script: return CompletionKind::Class;
        case SymbolKind::State: return CompletionKind::EnumMember;
        case SymbolKind::Signal:
        case SymbolKind::Event: return CompletionKind::Event;
        case SymbolKind::Field:
        case SymbolKind::RecordField:
        case SymbolKind::ValueMember: return CompletionKind::Field;
        case SymbolKind::Function: return CompletionKind::Function;
        case SymbolKind::Method: return CompletionKind::Method;
        case SymbolKind::Const:
        case SymbolKind::ConstArray: return CompletionKind::Constant;
        case SymbolKind::Enum:
        case SymbolKind::HostEnum: return CompletionKind::Enum;
        case SymbolKind::EnumMember:
        case SymbolKind::HostEnumMember: return CompletionKind::EnumMember;
        case SymbolKind::Record: return CompletionKind::Struct;
        case SymbolKind::HostFunction: return s.objectMember ? CompletionKind::Method : CompletionKind::Function;
        case SymbolKind::HostProperty: return CompletionKind::Property;
        case SymbolKind::Builtin:
            return !s.paramTypes.empty() ? CompletionKind::Function
                   : s.name == "Length"  ? CompletionKind::Property
                                         : CompletionKind::Constant;
        default: return CompletionKind::Variable;
    }
}

}  // namespace

// 기능 구현. Project 의 비공개 표를 읽는다
class Features {
public:
    explicit Features(const Project& project) : p_(project) {}

    // 호출할 수 있는 선언의 모양. params 에 인자마다 label 안의 [시작, 끝) 바이트를 넣는다
    std::string CallLabel(int id, std::vector<std::pair<size_t, size_t>>* params) const {
        const Symbol& s = p_.Sym(id);
        std::string label;
        if (s.kind != SymbolKind::Handler) {
            label = TypeName(s.type) + " ";
        }
        if (s.objectMember) {
            label += "object.";
        }
        label += s.name;
        label += "(";
        for (size_t i = 0; i < s.paramTypes.size(); i++) {
            if (i > 0) {
                label += ", ";
            }
            size_t start = label.size();
            label += TypeName(s.paramTypes[i]);
            if (s.variadic && i + 1 == s.paramTypes.size()) {
                label += "...";
            }
            if (i < s.paramNames.size() && !s.paramNames[i].empty()) {
                label += " " + s.paramNames[i];
            }
            if (params) {
                params->push_back({start, label.size()});
            }
        }
        label += ")";
        return label;
    }

    // 스크립트 바로 아래의 선언인가
    bool IsScriptMember(const Symbol& s) const {
        return s.parent >= 0 && p_.Sym(s.parent).kind == SymbolKind::Script;
    }

    // 자손과 호스트에게 보이는 스크립트 멤버인가(public 또는 override 를 적은 필드·함수·상수·시그널)
    bool IsPublicMember(const Symbol& s) const {
        if (!IsScriptMember(s) || s.isPrivate) {
            return false;
        }
        switch (s.kind) {
            case SymbolKind::Field:
            case SymbolKind::Method:
            case SymbolKind::Const:
            case SymbolKind::ConstArray:
            case SymbolKind::Signal: return true;
            default: return false;
        }
    }

    // 지금 스크립트가 override 로 바꿀 수 있는 조상의 자리: 공용 필드·공용 함수·상태·스크립트 바로 아래의 on·update.
    // 가까운 조상의 것이 먼저고 같은 자리는 한 번만 낸다. 지금 스크립트가 이미 선언한 자리는 뺀다
    std::vector<int> OverridableSlots(const Binder& binder) const {
        std::vector<int> out;
        const std::vector<int> chain = binder.ScriptChain();
        if (chain.size() < 2) {
            return out;
        }
        auto slotOf = [&](const Symbol& s) -> std::string {
            switch (s.kind) {
                case SymbolKind::Field: return IsPublicMember(s) ? "f:" + s.name : std::string();
                case SymbolKind::Method: return IsPublicMember(s) ? "m:" + s.name : std::string();
                case SymbolKind::State: return "s:" + s.name;
                case SymbolKind::Handler: return "h:" + s.name;
                default: return {};
            }
        };
        std::set<std::string> taken;
        std::set<std::string> ownNames;  // 지금 스크립트의 필드·함수·상수·시그널 이름(종류와 상관없이 겹칠 수 없다)
        for (size_t layer = 0; layer < chain.size(); layer++) {
            for (int id = 0; id < static_cast<int>(p_.symbols_.size()); id++) {
                const Symbol& s = p_.symbols_[id];
                if (s.parent != chain[layer] || s.file < 0) {
                    continue;
                }
                if (layer == 0) {
                    if (s.kind == SymbolKind::State || s.kind == SymbolKind::Handler) {
                        taken.insert(slotOf(s));
                    } else {
                        ownNames.insert(s.name);
                    }
                    continue;
                }
                const std::string slot = slotOf(s);
                const bool named = s.kind == SymbolKind::Field || s.kind == SymbolKind::Method;
                if (slot.empty() || (named && ownNames.contains(s.name)) || !taken.insert(slot).second) {
                    continue;
                }
                out.push_back(id);
            }
        }
        return out;
    }

    // override 뒤에 넣는 선언 한 줄(스니펫). 필드는 초기값 자리에, 나머지는 몸통 안에 커서를 둔다
    CompletionItem OverrideItem(int id) const {
        const Symbol& s = p_.Sym(id);
        CompletionItem item;
        item.kind = CompletionKindOf(s);
        item.detail = Declaration(id);
        item.documentation = "*" + Origin(id) + "*" + (s.doc.empty() ? "" : "\n\n" + s.doc);
        item.snippet = true;
        switch (s.kind) {
            case SymbolKind::Field:
                item.label = TypeName(s.type) + " " + s.name;
                item.insertText = item.label + " = $0;";
                break;
            case SymbolKind::Method:
                item.label = CallLabel(id, nullptr);
                item.insertText = item.label + " {\n\t$0\n}";
                break;
            case SymbolKind::State:
                item.label = "state " + s.name;
                item.insertText = item.label + " {\n\t$0\n}";
                break;
            default: {
                item.label = s.name;
                if (!s.paramTypes.empty()) {
                    const std::string params = CallLabel(id, nullptr);
                    item.label += params.substr(params.find('('));
                }
                item.insertText = item.label + " {\n\t$0\n}";
                break;
            }
        }
        item.sortText = "0" + item.label;
        return item;
    }

    std::string Declaration(int id) const {
        const Symbol& s = p_.Sym(id);
        // 소스에 적는 수식어. 맨 바깥 선언은 기본이 전역이라 private 만, 스크립트 멤버는 기본이 private 라 public·override 만 보인다
        std::string prefix;
        if (s.isOverride) {
            prefix = "override ";
        } else if (IsScriptMember(s)) {
            prefix = IsPublicMember(s) ? "public " : "";
        } else if (s.isPrivate) {
            prefix = "private ";
        }
        switch (s.kind) {
            case SymbolKind::Namespace: return "namespace " + s.name;
            case SymbolKind::Script: return prefix + "script " + s.name + (s.valueText.empty() ? "" : " : " + s.valueText);
            case SymbolKind::State: return prefix + (s.initial ? "initial " : "") + "state " + s.name;
            case SymbolKind::Signal: return prefix + "signal " + s.name;
            case SymbolKind::Field:
            case SymbolKind::Local:
                return prefix + TypeName(s.type) + " " + s.name + (s.valueText.empty() ? "" : " = " + s.valueText);
            case SymbolKind::Param: return TypeName(s.type) + " " + s.name;
            case SymbolKind::Const:
                return prefix + "const " + TypeName(s.type) + " " + s.name + (s.valueText.empty() ? "" : " = " + s.valueText);
            case SymbolKind::ConstArray: return prefix + "const " + TypeName(s.type) + " " + s.name;
            case SymbolKind::Function: return prefix + CallLabel(id, nullptr);
            case SymbolKind::Method: return prefix + CallLabel(id, nullptr);
            case SymbolKind::Handler: {
                if (s.name.starts_with("on ")) {
                    std::string label = prefix + s.name;
                    if (!s.paramTypes.empty()) {
                        std::string params = CallLabel(id, nullptr);
                        label += params.substr(params.find('('));
                    }
                    return label;
                }
                return prefix + s.name;
            }
            case SymbolKind::Enum: return prefix + "enum " + s.name;
            case SymbolKind::HostEnum: return "enum " + s.name;
            case SymbolKind::EnumMember:
            case SymbolKind::HostEnumMember: {
                std::string owner = s.parent >= 0 ? p_.Sym(s.parent).name + "." : std::string();
                if (s.hasValue) {
                    return owner + s.name + " = " + std::to_string(s.value);
                }
                return owner + s.name + (s.valueText.empty() ? "" : " = " + s.valueText);
            }
            case SymbolKind::Record: {
                std::string label = prefix + "record " + s.name + " {";
                for (size_t i = 0; i < s.paramTypes.size(); i++) {
                    label += " " + TypeName(s.paramTypes[i]) + " " + s.paramNames[i] + ";";
                }
                return label + " }";
            }
            case SymbolKind::RecordField:
                return TypeName(s.type) + " " + (s.parent >= 0 ? p_.Sym(s.parent).name + "." : "") + s.name;
            case SymbolKind::Event: return "on " + s.name;
            case SymbolKind::HostFunction: return CallLabel(id, nullptr);
            case SymbolKind::HostProperty: return TypeName(s.type) + " " + (s.objectMember ? "object." : "") + s.name;
            case SymbolKind::Builtin:
                if (!s.paramTypes.empty()) {
                    return CallLabel(id, nullptr);
                }
                return s.name == "Length" ? "int Length" : "const int " + s.name + " = " + std::to_string(p_.TickRate());
            case SymbolKind::ValueMember: return "float " + s.valueText + "." + s.name;
        }
        return s.name;
    }

    std::string Origin(int id) const {
        const Symbol& s = p_.Sym(id);
        std::string scopePrefix;
        if (s.isPrivate && s.parent < 0) {
            scopePrefix += "파일 비공개 · ";
        }
        if (!s.ns.empty()) {
            scopePrefix += "네임스페이스 " + s.ns + " · ";
        }
        auto ofScript = [&](const char* what) {
            int owner = s.parent;
            while (owner >= 0 && p_.Sym(owner).kind != SymbolKind::Script) {
                owner = p_.Sym(owner).parent;
            }
            const std::string member = std::string(IsPublicMember(s) ? "공용 " : "") + what;
            return owner >= 0 ? "스크립트 " + p_.Sym(owner).name + " 의 " + member : member;
        };
        switch (s.kind) {
            case SymbolKind::Namespace: return "네임스페이스";
            case SymbolKind::Script:
                return scopePrefix + (s.valueText.empty() ? "스크립트" : "스크립트 · 조상 " + s.valueText);
            case SymbolKind::State: return ofScript(s.initial ? "처음 상태" : "상태");
            case SymbolKind::Signal: return ofScript("시그널");
            case SymbolKind::Field: return ofScript("필드");
            case SymbolKind::Method: return ofScript("함수");
            case SymbolKind::Function: return scopePrefix + "함수";
            case SymbolKind::Handler: return ofScript("핸들러");
            case SymbolKind::Param: return "인자";
            case SymbolKind::Local: return s.inferred ? "지역 변수 · var 로 추론한 타입" : "지역 변수";
            case SymbolKind::Const:
            case SymbolKind::ConstArray: {
                std::string what = s.kind == SymbolKind::Const ? "상수" : "상수 배열 · 원소 " + s.valueText + "개";
                if (s.parent >= 0 && p_.Sym(s.parent).kind == SymbolKind::Script) {
                    return ofScript(what.c_str());
                }
                return s.parent >= 0 ? "지역 " + what : scopePrefix + what;
            }
            case SymbolKind::Enum: return scopePrefix + "enum";
            case SymbolKind::EnumMember: return "enum " + ScriptName(p_, s.parent) + " 의 멤버";
            case SymbolKind::Record: return scopePrefix + "record";
            case SymbolKind::RecordField: return "record " + ScriptName(p_, s.parent) + " 의 필드";
            case SymbolKind::Event: return "이벤트";
            case SymbolKind::HostFunction: {
                std::string origin = s.objectMember ? "호스트 object 메서드" : "호스트 함수";
                if (s.waits) {
                    origin += " · 트랙을 멈출 수 있다";
                }
                if (s.formatParam >= 0) {
                    origin += " · " + std::to_string(s.formatParam + 1) + "번째 인자가 포맷 문자열({0}, {1} …)";
                }
                if (s.variadic) {
                    origin += " · 가변 인자";
                }
                return origin;
            }
            case SymbolKind::HostProperty:
                return s.objectMember ? "호스트 object 속성(괄호 없이 읽는다)" : "호스트 속성(괄호 없이 읽는다)";
            case SymbolKind::HostEnum: return "호스트 enum";
            case SymbolKind::HostEnumMember: return "호스트 enum " + ScriptName(p_, s.parent) + " 의 멤버";
            case SymbolKind::Builtin: return "언어 내장";
            case SymbolKind::ValueMember: return s.valueText + " 성분";
        }
        return {};
    }

    // 컴파일러 모듈 안의 이름(컴파일러의 MakeSymbolName 과 같다): private 은 "__private#<파일 번호>#이름", 네임스페이스 선언은 "Ns.이름".
    // 프로젝트의 파일 번호가 CompiledResult 에 준 입력 순서와 같아 private 이름도 그대로 맞는다.
    // 스크립트 멤버는 스크립트 안의 이름이고, private 멤버는 선언한 스크립트를 붙인 내부 이름(PrivateMemberName)이다
    std::string ModuleName(int id) const {
        const Symbol& s = p_.Sym(id);
        if (s.parent >= 0 && p_.Sym(s.parent).kind == SymbolKind::Script) {
            if (!s.isPrivate) {
                return s.name;
            }
            const Symbol& owner = p_.Sym(s.parent);
            return PrivateMemberName(owner.ns.empty() ? owner.name : owner.ns + "." + owner.name, s.name);
        }
        if (s.isPrivate) {
            return std::string(kPrivateSymbolPrefix) + std::to_string(s.file) + "#" + s.name;
        }
        return s.ns.empty() ? s.name : s.ns + "." + s.name;
    }

    // 초기값 원문이 리터럴 하나(앞의 - 포함)인가. 그러면 컴파일된 값이 원문과 같아 따로 적지 않는다
    static bool IsPlainLiteral(std::string_view text) {
        const std::vector<Token> tokens = Lex(text);
        size_t i = !tokens.empty() && tokens[0].kind == TokenKind::Minus ? 1 : 0;
        if (i + 1 >= tokens.size() || tokens[i + 1].kind != TokenKind::Eof) {
            return false;
        }
        switch (tokens[i].kind) {
            case TokenKind::Int:
            case TokenKind::Float:
            case TokenKind::String:
            case TokenKind::KwTrue:
            case TokenKind::KwFalse:
            case TokenKind::KwNil: return true;
            default: return false;
        }
    }

    // 모듈 값을 소스 모양으로 적는다. 문자열은 따옴표로 감싸고, enum 은 값이 같은 멤버 이름이다
    std::string ValueText(const Value& value, TypeKind kind, int typeSymbol, const StringPool& strings) const {
        if (value.type == ValueType::Int && kind == TypeKind::Enum && typeSymbol >= 0) {
            for (int i = 0; i < p_.SymbolCount(); i++) {
                const Symbol& m = p_.Sym(i);
                if (m.parent == typeSymbol && m.hasValue && m.value == value.integer &&
                    (m.kind == SymbolKind::EnumMember || m.kind == SymbolKind::HostEnumMember)) {
                    return p_.Sym(typeSymbol).name + "." + m.name;
                }
            }
        }
        return Repr(value, strings);
    }

    // 상수·상수 배열의 컴파일된 값. 스칼라는 초기값이 리터럴 하나가 아닐 때만(식, 다른 상수, 초 리터럴), 배열은 늘 원소를 적는다.
    // 모듈에 남지 않는 것(지역 상수, 레코드 상수)과 컴파일 오류가 있는 프로젝트는 빈 값이다
    std::string ConstValueLine(int id) const {
        const Symbol& s = p_.Sym(id);
        const Project::Compiled& compiled = p_.CompiledResult();
        if ((s.kind != SymbolKind::Const && s.kind != SymbolKind::ConstArray) || !compiled.result.module) {
            return {};
        }
        const Module& m = *compiled.result.module;
        const ConstantInfo* info = nullptr;
        if (s.parent < 0) {
            info = m.FindConstant(ModuleName(id));
        } else if (p_.Sym(s.parent).kind == SymbolKind::Script) {
            if (const int script = m.FindScript(ModuleName(s.parent)); script >= 0) {
                info = m.scripts[static_cast<size_t>(script)].FindConstant(ModuleName(id));
            }
        }
        if (!info) {
            return {};
        }
        if (const ConstArray* array = m.ArrayOf(*info)) {
            constexpr size_t kShown = 8;
            std::string text = "{ ";
            for (size_t i = 0; i < array->elements.size() && i < kShown; i++) {
                text += (i > 0 ? ", " : "") + ValueText(array->elements[i], s.type.element, s.type.symbol, compiled.strings);
            }
            return "값: `" + text + (array->elements.size() > kShown ? ", … }`" : " }`");
        }
        const std::string text = ValueText(info->value, s.type.kind, s.type.symbol, compiled.strings);
        return IsPlainLiteral(s.valueText) || text == s.valueText ? std::string() : "값: `" + text + "`";
    }

    // 필드의 초기값을 그 필드를 가진 스크립트(담은 스크립트와 자손)마다 적는다. 자손이 값을 바꿔 스크립트마다 다르거나
    // 초기값이 식일 때만 적는다. 컴파일 오류가 있는 프로젝트는 빈 값이다
    std::string FieldValuesLine(int id) const {
        const Symbol& s = p_.Sym(id);
        const Project::Compiled& compiled = p_.CompiledResult();
        if (s.kind != SymbolKind::Field || s.parent < 0 || !compiled.result.module) {
            return {};
        }
        const Module& m = *compiled.result.module;
        const int owner = s.parent;
        std::vector<int> scripts{owner};
        for (int i = 0; i < p_.SymbolCount(); i++) {
            const Symbol& sc = p_.Sym(i);
            if (i == owner || sc.kind != SymbolKind::Script || sc.file < 0) {
                continue;
            }
            int cur = i;
            for (int depth = 0; cur >= 0 && cur != owner && depth < 32; depth++) {
                auto base = p_.scriptBase_.find(cur);
                cur = base == p_.scriptBase_.end() ? -1 : base->second;
            }
            if (cur == owner) {
                scripts.push_back(i);
            }
        }
        std::string line;
        std::string first;
        bool show = !IsPlainLiteral(s.valueText);
        const std::string fieldName = ModuleName(id);
        for (int sc : scripts) {
            const int script = m.FindScript(ModuleName(sc));
            const int field = script >= 0 ? m.scripts[static_cast<size_t>(script)].FindField(fieldName) : -1;
            if (field < 0) {
                continue;
            }
            const std::string value = ValueText(m.scripts[static_cast<size_t>(script)].fields[static_cast<size_t>(field)].initial,
                                                s.type.kind, s.type.symbol, compiled.strings);
            if (line.empty()) {
                first = value;
            }
            show |= value != first;
            line += (line.empty() ? "" : " · ") + p_.Sym(sc).name + " `" + value + "`";
        }
        return show && !line.empty() ? "초기값: " + line : std::string();
    }

    // 선언 모양과 출처, 선언 위 설명 주석. 상수·필드는 컴파일된 값(ConstValueLine·FieldValuesLine)을 덧붙인다
    std::string HoverMarkdown(int id) const {
        const Symbol& s = p_.Sym(id);
        std::string md = "```loom\n" + Declaration(id) + "\n```\n";
        std::string origin = Origin(id);
        if (s.kind == SymbolKind::Event) {
            int handlers = 0;
            for (const SymbolLocation& loc : p_.References(id, true)) {
                const SourceFile& f = p_.File(loc.file);
                std::string_view line = LineText(f, loc.pos.line);
                (void)line;
                handlers++;
            }
            origin += " · 이 프로젝트에서 " + std::to_string(handlers) + "곳이 받는다(on·ignore)";
        }
        md += "*" + origin + "*";
        if (const std::string value = ConstValueLine(id); !value.empty()) {
            md += "\n\n" + value;
        } else if (const std::string values = FieldValuesLine(id); !values.empty()) {
            md += "\n\n" + values;
        }
        if (!s.doc.empty()) {
            md += "\n\n" + s.doc;
        }
        return md;
    }

    CompletionItem ItemFor(int id, const char* sortGroup) const {
        const Symbol& s = p_.Sym(id);
        CompletionItem item;
        item.label = s.name;
        item.kind = CompletionKindOf(s);
        item.detail = Declaration(id);
        item.documentation = "*" + Origin(id) + "*" + (s.doc.empty() ? "" : "\n\n" + s.doc);
        item.sortText = std::string(sortGroup) + s.name;
        if (IsCallable(s)) {
            item.snippet = true;
            if (s.paramTypes.empty()) {
                item.insertText = s.name + "()";
            } else {
                item.insertText = s.name + "($0)";
                item.triggerSignature = true;
            }
        }
        return item;
    }

    // 자리 앞(start < pos)의 마지막 토큰 번호. 없으면 -1
    int TokenBefore(const SourceFile& f, Position pos) const {
        auto it = std::lower_bound(f.tokens.begin(), f.tokens.end(), pos,
                                   [](const Token& t, Position p) { return TokenStart(t) < p; });
        int index = static_cast<int>(it - f.tokens.begin()) - 1;
        while (index >= 0 && f.tokens[index].kind == TokenKind::Eof) {
            index--;
        }
        return index;
    }

    // 자리가 주석이나 문자열 안인가
    bool InCommentOrString(int file, Position pos) const {
        const SourceFile& f = p_.File(file);
        size_t end = p_.OffsetOf(file, pos);
        enum { Code, Line, Block, String } state = Code;
        for (size_t i = 0; i < end && i < f.text.size(); i++) {
            char c = f.text[i];
            char next = i + 1 < f.text.size() ? f.text[i + 1] : '\0';
            switch (state) {
                case Code:
                    if (c == '/' && next == '/') {
                        state = Line;
                        i++;
                    } else if (c == '/' && next == '*') {
                        state = Block;
                        i++;
                    } else if (c == '"') {
                        state = String;
                    }
                    break;
                case Line:
                    if (c == '\n') {
                        state = Code;
                    }
                    break;
                case Block:
                    if (c == '*' && next == '/') {
                        state = Code;
                        i++;
                    }
                    break;
                case String:
                    if (c == '\\') {
                        i++;
                    } else if (c == '"' || c == '\n') {
                        state = Code;
                    }
                    break;
            }
        }
        return state != Code;
    }

    // 점(dot 번째 토큰) 앞 받는 쪽 식의 원문. 이름·self·호출·첨자·멤버 사슬만 받는다
    std::string ReceiverSource(const SourceFile& f, int dot) const {
        int k = dot - 1;
        int start = -1;
        while (k >= 0) {
            TokenKind kind = f.tokens[k].kind;
            if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket) {
                int open = f.match[k];
                if (open < 0) {
                    return {};
                }
                k = open - 1;
                start = open;
                continue;
            }
            if (kind == TokenKind::Identifier || kind == TokenKind::KwSelf || IsTypeKeyword(kind)) {
                start = k;
                if (k >= 2 && f.tokens[k - 1].kind == TokenKind::Dot) {
                    k -= 2;
                    continue;
                }
                break;
            }
            break;
        }
        if (start < 0 || start >= dot) {
            return {};
        }
        const char* base = f.text.data();
        size_t begin = static_cast<size_t>(f.tokens[start].text.data() - base);
        const Token& last = f.tokens[dot - 1];
        size_t end = static_cast<size_t>(last.text.data() - base) + last.text.size();
        return f.text.substr(begin, end - begin);
    }

    std::vector<CompletionItem> MemberItems(const TypeRef& receiver, const Binder& binder) const {
        std::vector<CompletionItem> items;
        auto addMembers = [&](int owner) {
            auto members = p_.members_.find(owner);
            if (owner < 0 || members == p_.members_.end()) {
                return;
            }
            for (const auto& [name, id] : members->second) {
                items.push_back(ItemFor(id, "1"));
            }
        };
        switch (receiver.kind) {
            case TypeKind::NamespaceName: {
                auto nsIt = p_.nsGlobals_.find(receiver.name);
                if (nsIt != p_.nsGlobals_.end()) {
                    for (const auto& [name, id] : nsIt->second) {
                        items.push_back(ItemFor(id, "1"));
                    }
                }
                break;
            }
            case TypeKind::EnumName:
            case TypeKind::Record:
                addMembers(receiver.symbol >= 0 ? receiver.symbol : binder.LookupType(receiver.name, receiver.qualifier));
                break;
            case TypeKind::ConstArray: items.push_back(ItemFor(p_.lengthSymbol_, "1")); break;
            case TypeKind::Vec2:
            case TypeKind::Vec3:
            case TypeKind::Vec4:
            case TypeKind::Quat:
            case TypeKind::Color: {
                auto it = p_.valueMembers_.find(receiver.kind);
                if (it != p_.valueMembers_.end()) {
                    for (int id : it->second) {
                        items.push_back(ItemFor(id, "1"));
                    }
                }
                break;
            }
            case TypeKind::Object:
                for (const auto& [name, id] : p_.hostObject_) {
                    items.push_back(ItemFor(id, "1"));
                }
                break;
            default: break;
        }
        return items;
    }

    std::vector<CompletionItem> Complete(int file, Position pos) const {
        std::vector<CompletionItem> items;
        if (file < 0 || file >= p_.FileCount() || InCommentOrString(file, pos)) {
            return items;
        }
        const SourceFile& f = p_.File(file);
        // 입력 중인 낱말(이름·키워드)이 있으면 그 앞 토큰이 문맥이다
        int last = TokenBefore(f, pos);
        int ctx = last;
        if (last >= 0) {
            const Token& t = f.tokens[last];
            if ((t.kind == TokenKind::Identifier || IsKeyword(t.kind)) && TokenEnd(t) >= pos) {
                ctx = last - 1;
            }
        }
        TokenKind ctxKind = ctx >= 0 ? f.tokens[ctx].kind : TokenKind::Eof;

        Binder binder(const_cast<Project&>(p_));  // 기록하지 않는 묶기라 프로젝트를 바꾸지 않는다
        binder.EnterAt(file, pos);
        ScopeKind level = binder.InnermostKind();

        if (ctxKind == TokenKind::Dot) {
            std::string receiver = ReceiverSource(f, ctx);
            if (receiver.empty()) {
                return items;
            }
            return MemberItems(binder.TypeOfSource(receiver), binder);
        }
        if (ctxKind == TokenKind::KwGo) {
            std::set<std::string> seen;
            for (int s : binder.ScriptChain()) {
                auto states = p_.states_.find(s);
                if (states == p_.states_.end()) {
                    continue;
                }
                for (const auto& [name, id] : states->second) {
                    if (seen.insert(name).second) {
                        items.push_back(ItemFor(id, "0"));
                    }
                }
            }
            return items;
        }
        if (ctxKind == TokenKind::KwEmit) {
            for (int s : binder.ScriptChain()) {
                auto members = p_.members_.find(s);
                if (members == p_.members_.end()) {
                    continue;
                }
                for (const auto& [name, id] : members->second) {
                    if (p_.Sym(id).kind == SymbolKind::Signal && binder.SeesMember(s, id)) {
                        items.push_back(ItemFor(id, "0"));
                    }
                }
            }
            return items;
        }
        bool afterIgnore = false;
        for (int k = ctx; k >= 0 && (f.tokens[k].kind == TokenKind::Comma || f.tokens[k].kind == TokenKind::Identifier ||
                                     f.tokens[k].kind == TokenKind::KwIgnore);
             k--) {
            if (f.tokens[k].kind == TokenKind::KwIgnore) {
                afterIgnore = ctxKind == TokenKind::KwIgnore || ctxKind == TokenKind::Comma;
                break;
            }
        }
        // override 뒤에는 조상이 내주는 자리만 낸다: override on 뒤에는 조상의 on 이벤트, override [initial] state 뒤에는 조상의 상태
        const bool overriding = level == ScopeKind::Script && ctx >= 1 &&
                                (f.tokens[ctx - 1].kind == TokenKind::KwOverride ||
                                 (ctxKind == TokenKind::KwState && f.tokens[ctx - 1].kind == TokenKind::KwInitial && ctx >= 2 &&
                                  f.tokens[ctx - 2].kind == TokenKind::KwOverride));
        if (overriding && (ctxKind == TokenKind::KwOn || ctxKind == TokenKind::KwState)) {
            for (int id : OverridableSlots(binder)) {
                const Symbol& s = p_.Sym(id);
                if (ctxKind == TokenKind::KwState && s.kind == SymbolKind::State) {
                    items.push_back(ItemFor(id, "0"));
                } else if (ctxKind == TokenKind::KwOn && s.kind == SymbolKind::Handler && s.name.starts_with("on ")) {
                    if (auto event = p_.events_.find(s.name.substr(3)); event != p_.events_.end()) {
                        items.push_back(ItemFor(event->second, "0"));
                    }
                }
            }
            return items;
        }
        if (ctxKind == TokenKind::KwOn) {
            for (const auto& [name, id] : p_.events_) {
                items.push_back(ItemFor(id, "0"));
            }
            return items;
        }
        if (afterIgnore) {
            // ignore 는 스크립트 바로 아래(조상 포함)에 on 이 있는 이벤트만 막을 수 있다
            std::vector<int> chain = binder.ScriptChain();
            std::set<std::string> handled;
            for (const Symbol& sym : p_.symbols_) {
                if (sym.kind == SymbolKind::Handler && sym.name.starts_with("on ") &&
                    std::find(chain.begin(), chain.end(), sym.parent) != chain.end()) {
                    handled.insert(sym.name.substr(3));
                }
            }
            for (const auto& [name, id] : p_.events_) {
                if (handled.contains(name)) {
                    items.push_back(ItemFor(id, "0"));
                }
            }
            return items;
        }
        if (ctxKind == TokenKind::Colon && ctx >= 2 && f.tokens[ctx - 2].kind == TokenKind::KwScript) {
            std::set<std::string> seenScripts;
            auto addScript = [&](const std::string& name, int id) {
                if (p_.Sym(id).kind == SymbolKind::Script && name != f.tokens[ctx - 1].text &&
                    seenScripts.insert(name).second) {
                    items.push_back(ItemFor(id, "0"));
                }
            };
            if (auto priv = p_.filePrivates_.find(file); priv != p_.filePrivates_.end()) {
                for (const auto& [name, id] : priv->second) addScript(name, id);
            }
            if (!f.ns.empty()) {
                if (auto nsIt = p_.nsGlobals_.find(f.ns); nsIt != p_.nsGlobals_.end()) {
                    for (const auto& [name, id] : nsIt->second) addScript(name, id);
                }
            }
            for (const auto& [name, id] : p_.globals_) addScript(name, id);
            for (const auto& [name, id] : p_.namespaces_) {
                if (seenScripts.insert(name).second) {
                    items.push_back(ItemFor(id, "1"));
                }
            }
            return items;
        }
        // 새 이름을 짓는 자리(선언 이름)에는 제안하지 않는다
        bool declaringName = ctxKind == TokenKind::Identifier || ctxKind == TokenKind::KwNamespace ||
                             ctxKind == TokenKind::KwScript || ctxKind == TokenKind::KwSignal ||
                             ctxKind == TokenKind::KwEnum || ctxKind == TokenKind::KwRecord ||
                             IsTypeKeyword(ctxKind) ||
                             (ctxKind == TokenKind::KwState && level != ScopeKind::Body &&
                              level != ScopeKind::Block) ||
                             (ctxKind == TokenKind::RightBracket && ctx >= 1 &&
                              f.tokens[ctx - 1].kind == TokenKind::LeftBracket);
        if (declaringName) {
            return items;
        }

        auto keywords = [&](std::initializer_list<const char*> words) {
            for (const char* w : words) {
                CompletionItem item;
                item.label = w;
                item.kind = CompletionKind::Keyword;
                item.sortText = std::string("5") + w;
                items.push_back(std::move(item));
            }
        };
        auto types = [&]() {
            keywords({"int", "float", "bool", "string", "object", "vec2", "vec3", "vec4", "quat", "color"});
        };
        std::set<std::string> seen;
        auto add = [&](int id, const char* group) {
            if (id >= 0 && seen.insert(p_.Sym(id).name).second) {
                items.push_back(ItemFor(id, group));
            }
        };
        auto addTypes = [&]() {
            auto addFrom = [&](const std::map<std::string, int, std::less<>>& tbl) {
                for (const auto& [name, id] : tbl) {
                    SymbolKind kind = p_.Sym(id).kind;
                    if (kind == SymbolKind::Record || kind == SymbolKind::Enum) {
                        add(id, "2");
                    }
                }
            };
            if (auto priv = p_.filePrivates_.find(file); priv != p_.filePrivates_.end()) addFrom(priv->second);
            if (!f.ns.empty()) {
                if (auto nsIt = p_.nsGlobals_.find(f.ns); nsIt != p_.nsGlobals_.end()) addFrom(nsIt->second);
            }
            addFrom(p_.globals_);
            for (const auto& [name, id] : p_.namespaces_) {
                add(id, "3");
            }
        };

        if (ctxKind == TokenKind::KwConst) {
            types();
            addTypes();
            return items;
        }
        if (ctxKind == TokenKind::KwPrivate || ctxKind == TokenKind::KwPublic) {
            if (level == ScopeKind::Script) {
                keywords({"const", "signal", "void"});
            } else {
                keywords({"script", "enum", "record", "const", "void"});
            }
            types();
            addTypes();
            return items;
        }
        if (ctxKind == TokenKind::KwOverride) {
            // 조상의 바꿀 수 있는 자리를 선언째 넣는다. 직접 적을 때 쓰는 키워드와 타입도 함께 낸다
            if (level == ScopeKind::Script) {
                for (int id : OverridableSlots(binder)) {
                    items.push_back(OverrideItem(id));
                }
                keywords({"state", "initial", "on", "update", "void"});
                types();
                addTypes();
            }
            return items;
        }
        if (level == ScopeKind::State) {
            keywords({"enter", "update", "exit", "on", "ignore"});
            return items;
        }
        if (level == ScopeKind::Script) {
            keywords({"state", "initial", "signal", "const", "on", "update", "void", "public", "private", "override"});
            types();
            addTypes();
            return items;
        }

        // 식·문장 자리: 지역 → 스크립트 멤버 → 파일 private·네임스페이스·전역 → 호스트 → 내장 → 네임스페이스 이름
        for (int id : binder.VisibleLocals()) {
            add(id, "0");
        }
        for (int s : binder.ScriptChain()) {
            auto members = p_.members_.find(s);
            if (members == p_.members_.end()) {
                continue;
            }
            for (const auto& [name, id] : members->second) {
                if (binder.SeesMember(s, id)) {
                    add(id, "1");
                }
            }
        }
        auto addTopValues = [&](const std::map<std::string, int, std::less<>>& tbl) {
            for (const auto& [name, id] : tbl) {
                if (p_.Sym(id).kind != SymbolKind::Script) {
                    add(id, "2");
                }
            }
        };
        if (auto priv = p_.filePrivates_.find(file); priv != p_.filePrivates_.end()) addTopValues(priv->second);
        if (!f.ns.empty()) {
            if (auto nsIt = p_.nsGlobals_.find(f.ns); nsIt != p_.nsGlobals_.end()) addTopValues(nsIt->second);
        }
        addTopValues(p_.globals_);
        for (const auto& [name, id] : p_.hostGlobal_) {
            add(id, "3");
        }
        for (const auto& [name, id] : p_.builtins_) {
            add(id, "3");
        }
        for (const auto& [name, id] : p_.namespaces_) {
            add(id, "4");
        }
        if (level == ScopeKind::File) {
            keywords({"namespace", "private", "public", "script", "enum", "record", "const", "void", "var"});
            types();
        } else {
            keywords({"if", "else", "while", "for", "switch", "case", "default", "return", "break", "continue", "wait",
                      "until", "watch", "defer", "go", "emit", "track", "var", "const", "true", "false", "nil", "self",
                      "state"});
            types();
        }
        return items;
    }

    std::optional<SignatureResult> Signature(int file, Position pos) const {
        if (file < 0 || file >= p_.FileCount() || InCommentOrString(file, pos)) {
            return std::nullopt;
        }
        const SourceFile& f = p_.File(file);
        int commas = 0;
        int open = -1;
        for (int k = TokenBefore(f, pos); k >= 0; k--) {
            TokenKind kind = f.tokens[k].kind;
            if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket) {
                if (f.match[k] < 0) {
                    return std::nullopt;
                }
                k = f.match[k];
                continue;
            }
            if (kind == TokenKind::LeftParen) {
                open = k;
                break;
            }
            if (kind == TokenKind::LeftBrace || kind == TokenKind::RightBrace || kind == TokenKind::Semicolon) {
                return std::nullopt;
            }
            if (kind == TokenKind::Comma) {
                commas++;
            }
        }
        if (open < 1) {
            return std::nullopt;
        }
        const Token& callee = f.tokens[open - 1];
        SignatureResult result;
        static const std::pair<TokenKind, const char*> constructs[] = {
            {TokenKind::KwVec2, "vec2 vec2(float x, float y)"},
            {TokenKind::KwVec3, "vec3 vec3(float x, float y, float z)"},
            {TokenKind::KwVec4, "vec4 vec4(float x, float y, float z, float w)"},
            {TokenKind::KwQuat, "quat quat(float x, float y, float z, float w)"},
            {TokenKind::KwColor, "color color(float r, float g, float b, float a)"},
        };
        for (const auto& [kind, label] : constructs) {
            if (callee.kind == kind) {
                result.label = label;
                size_t at = result.label.find('(') + 1;
                while (at < result.label.size()) {
                    size_t end = result.label.find_first_of(",)", at);
                    result.params.push_back({at, end});
                    at = end + 2;
                }
                result.documentation = kind == TokenKind::KwColor ? "*값 타입 생성. a 를 빼면 1.0 이다*"
                                                                  : "*값 타입 생성*";
                result.activeParameter = std::min(commas, static_cast<int>(result.params.size()) - 1);
                return result;
            }
        }
        if (callee.kind != TokenKind::Identifier) {
            return std::nullopt;
        }
        Binder binder(const_cast<Project&>(p_));
        binder.EnterAt(file, pos);
        int id = -1;
        if (open >= 3 && f.tokens[open - 2].kind == TokenKind::Dot) {
            std::string receiver = ReceiverSource(f, open - 2);
            if (!receiver.empty()) {
                id = binder.LookupMember(binder.TypeOfSource(receiver), callee.text);
            }
        } else {
            id = binder.LookupCallee(callee.text);
        }
        if (id < 0 || !IsCallable(p_.Sym(id))) {
            return std::nullopt;
        }
        const Symbol& s = p_.Sym(id);
        result.label = CallLabel(id, &result.params);
        result.documentation = "*" + Origin(id) + "*" + (s.doc.empty() ? "" : "\n\n" + s.doc);
        int count = static_cast<int>(result.params.size());
        result.activeParameter = count == 0 ? 0 : std::min(commas, count - 1);
        return result;
    }

    std::optional<HoverResult> Hover(int file, Position pos) const {
        if (file < 0 || file >= p_.FileCount()) {
            return std::nullopt;
        }
        Range range;
        int id = p_.SymbolAt(file, pos, &range);
        if (id >= 0) {
            return HoverResult{HoverMarkdown(id), range};
        }
        const SourceFile& f = p_.File(file);
        int k = TokenBefore(f, {pos.line, pos.column + 1});
        if (k < 0) {
            return std::nullopt;
        }
        const Token& t = f.tokens[k];
        if (TokenEnd(t) < pos) {
            return std::nullopt;
        }
        Range tokenRange{TokenStart(t), TokenEnd(t)};
        if (const char* doc = KeywordDoc(t.kind)) {
            return HoverResult{"```loom\n" + std::string(t.text) + "\n```\n" + doc, tokenRange};
        }
        if (t.kind == TokenKind::Seconds) {
            double seconds = std::strtod(std::string(t.text.substr(0, t.text.size() - 1)).c_str(), nullptr);
            long long ticks = std::llround(seconds * p_.TickRate());
            return HoverResult{std::to_string(ticks) + "틱 (초당 " + std::to_string(p_.TickRate()) + "틱 기준)",
                               tokenRange};
        }
        return std::nullopt;
    }

    bool OutlineChild(const Symbol& s) const {
        switch (s.kind) {
            case SymbolKind::Field:
            case SymbolKind::Method:
            case SymbolKind::Signal:
            case SymbolKind::State:
            case SymbolKind::Handler:
            case SymbolKind::EnumMember:
            case SymbolKind::RecordField: return true;
            case SymbolKind::Const:
            case SymbolKind::ConstArray: return s.parent >= 0 && p_.Sym(s.parent).kind == SymbolKind::Script;
            default: return false;
        }
    }

    OutlineItem OutlineOf(int id, const std::map<int, std::vector<int>>& children) const {
        const Symbol& s = p_.Sym(id);
        OutlineItem item;
        item.name = s.name;
        item.kind = s.kind;
        item.selection = {s.pos, {s.pos.line, s.pos.column + s.length}};
        item.range = s.extent;
        if (item.selection.start < item.range.start) {
            item.range.start = item.selection.start;
        }
        if (item.range.end < item.selection.end) {
            item.range.end = item.selection.end;
        }
        switch (s.kind) {
            case SymbolKind::Function:
            case SymbolKind::Method: {
                std::string label = CallLabel(id, nullptr);
                item.detail = label.substr(label.find('('));
                break;
            }
            case SymbolKind::Field:
            case SymbolKind::Const:
            case SymbolKind::ConstArray:
            case SymbolKind::RecordField: item.detail = TypeName(s.type); break;
            case SymbolKind::Script: item.detail = s.valueText.empty() ? "" : ": " + s.valueText; break;
            case SymbolKind::State: item.detail = s.initial ? "initial" : ""; break;
            case SymbolKind::EnumMember: item.detail = s.hasValue ? std::to_string(s.value) : ""; break;
            default: break;
        }
        auto it = children.find(id);
        if (it != children.end()) {
            for (int child : it->second) {
                item.children.push_back(OutlineOf(child, children));
            }
        }
        return item;
    }

    std::vector<OutlineItem> Outline(int file) const {
        std::vector<OutlineItem> out;
        if (file < 0 || file >= p_.FileCount()) {
            return out;
        }
        const SourceFile& f = p_.File(file);
        std::map<int, std::vector<int>> children;
        for (int id : f.declared) {
            const Symbol& s = p_.Sym(id);
            if (s.parent >= 0 && OutlineChild(s)) {
                children[s.parent].push_back(id);
            }
        }
        for (int id : f.outline) {
            out.push_back(OutlineOf(id, children));
        }
        return out;
    }

    std::vector<SemanticToken> Semantic(int file) const {
        std::vector<SemanticToken> out;
        if (file < 0 || file >= p_.FileCount()) {
            return out;
        }
        for (const Occurrence& o : p_.File(file).occurrences) {
            const Symbol& s = p_.Sym(o.symbol);
            int type = -1;
            int mods = o.declaration ? kSemDeclaration : 0;
            switch (s.kind) {
                case SymbolKind::Namespace: type = kSemType; break;
                case SymbolKind::Script: type = kSemClass; break;
                case SymbolKind::Record: type = kSemStruct; break;
                case SymbolKind::Enum: type = kSemEnum; break;
                case SymbolKind::HostEnum: type = kSemEnum; mods |= kSemDefaultLibrary; break;
                case SymbolKind::State: type = kSemType; break;
                case SymbolKind::Param: type = kSemParameter; break;
                case SymbolKind::Local: type = kSemVariable; break;
                case SymbolKind::Const:
                case SymbolKind::ConstArray: type = kSemVariable; mods |= kSemReadonly; break;
                case SymbolKind::Field:
                case SymbolKind::RecordField:
                case SymbolKind::ValueMember: type = kSemProperty; break;
                case SymbolKind::HostProperty: type = kSemProperty; mods |= kSemDefaultLibrary | kSemReadonly; break;
                case SymbolKind::EnumMember: type = kSemEnumMember; mods |= kSemReadonly; break;
                case SymbolKind::HostEnumMember: type = kSemEnumMember; mods |= kSemReadonly | kSemDefaultLibrary; break;
                case SymbolKind::Signal:
                case SymbolKind::Event: type = kSemEvent; break;
                case SymbolKind::Function: type = kSemFunction; break;
                case SymbolKind::Method: type = kSemMethod; break;
                case SymbolKind::HostFunction:
                    type = s.objectMember ? kSemMethod : kSemFunction;
                    mods |= kSemDefaultLibrary | (s.waits ? kSemAsync : 0);
                    break;
                case SymbolKind::Builtin:
                    type = !s.paramTypes.empty() ? kSemFunction : s.name == "Length" ? kSemProperty : kSemVariable;
                    mods |= kSemDefaultLibrary | (s.paramTypes.empty() ? kSemReadonly : 0);
                    break;
                case SymbolKind::Handler: break;
            }
            if (type >= 0) {
                out.push_back({o.pos, o.length, type, mods});
            }
        }
        return out;
    }

private:
    const Project& p_;
};

std::string Project::Declaration(int symbol) const { return Features(*this).Declaration(symbol); }
std::string Project::Origin(int symbol) const { return Features(*this).Origin(symbol); }
std::optional<HoverResult> Project::Hover(int file, Position pos) const { return Features(*this).Hover(file, pos); }
std::vector<CompletionItem> Project::Complete(int file, Position pos) const {
    return Features(*this).Complete(file, pos);
}
std::optional<SignatureResult> Project::Signature(int file, Position pos) const {
    return Features(*this).Signature(file, pos);
}
std::vector<OutlineItem> Project::Outline(int file) const { return Features(*this).Outline(file); }
std::vector<SemanticToken> Project::SemanticTokens(int file) const { return Features(*this).Semantic(file); }

}  // namespace loom::lsp
