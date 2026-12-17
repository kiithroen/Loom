#include "Lsp/Analysis.h"

#include <algorithm>
#include <cctype>

#include "Loom/Builtins.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Lsp/Binder.h"

namespace loom::lsp {

// ---- 공용 도우미 -------------------------------------------------------------------------------------------------

int CodepointLength(std::string_view text) {
    int count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

Position TokenStart(const Token& token) { return {token.line, token.column}; }

Position TokenEnd(const Token& token) {
    if (token.kind == TokenKind::Error || token.kind == TokenKind::Eof) {
        return TokenStart(token);
    }
    return {token.line, token.column + CodepointLength(token.text)};
}

std::string_view LineText(const SourceFile& file, int line) {
    if (line < 1 || line > static_cast<int>(file.lineStarts.size())) {
        return {};
    }
    size_t begin = file.lineStarts[line - 1];
    size_t end = line < static_cast<int>(file.lineStarts.size()) ? file.lineStarts[line] : file.text.size();
    std::string_view text = std::string_view(file.text).substr(begin, end - begin);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

TypeRef FromHostType(HostType type) {
    switch (type) {
        case HostType::Bool: return {TypeKind::Bool};
        case HostType::Int: return {TypeKind::Int};
        case HostType::Float: return {TypeKind::Float};
        case HostType::String: return {TypeKind::String};
        case HostType::Object: return {TypeKind::Object};
        case HostType::Vec2: return {TypeKind::Vec2};
        case HostType::Vec3: return {TypeKind::Vec3};
        case HostType::Vec4: return {TypeKind::Vec4};
        case HostType::Quat: return {TypeKind::Quat};
        case HostType::Color: return {TypeKind::Color};
        case HostType::Any: return {TypeKind::Any};
    }
    return {};
}

TypeRef TypeFromKeyword(TokenKind kind) {
    switch (kind) {
        case TokenKind::KwInt: return {TypeKind::Int};
        case TokenKind::KwFloat: return {TypeKind::Float};
        case TokenKind::KwBool: return {TypeKind::Bool};
        case TokenKind::KwString: return {TypeKind::String};
        case TokenKind::KwObject: return {TypeKind::Object};
        case TokenKind::KwVec2: return {TypeKind::Vec2};
        case TokenKind::KwVec3: return {TypeKind::Vec3};
        case TokenKind::KwVec4: return {TypeKind::Vec4};
        case TokenKind::KwQuat: return {TypeKind::Quat};
        case TokenKind::KwColor: return {TypeKind::Color};
        case TokenKind::KwVoid: return {TypeKind::Void};
        default: return {};
    }
}

namespace {

const char* KindName(TypeKind kind) {
    switch (kind) {
        case TypeKind::Unknown: return "?";
        case TypeKind::Void: return "void";
        case TypeKind::Nil: return "nil";
        case TypeKind::Bool: return "bool";
        case TypeKind::Int: return "int";
        case TypeKind::Float: return "float";
        case TypeKind::String: return "string";
        case TypeKind::Object: return "object";
        case TypeKind::Vec2: return "vec2";
        case TypeKind::Vec3: return "vec3";
        case TypeKind::Vec4: return "vec4";
        case TypeKind::Quat: return "quat";
        case TypeKind::Color: return "color";
        case TypeKind::Any: return "any";
        default: return "?";
    }
}

bool IsNumber(TypeKind k) { return k == TypeKind::Int || k == TypeKind::Float || k == TypeKind::Enum; }
bool IsVectorLike(TypeKind k) {
    return k == TypeKind::Vec2 || k == TypeKind::Vec3 || k == TypeKind::Vec4 || k == TypeKind::Color;
}

TypeRef Merge(const TypeRef& a, const TypeRef& b) {
    if (a.kind == TypeKind::Unknown || a.kind == TypeKind::Nil) {
        return b;
    }
    if ((a.kind == TypeKind::Int && b.kind == TypeKind::Float) || (a.kind == TypeKind::Float && b.kind == TypeKind::Int)) {
        return {TypeKind::Float};
    }
    return a;
}

TypeRef BinaryType(TokenKind op, const TypeRef& l, const TypeRef& r) {
    switch (op) {
        case TokenKind::EqualEqual:
        case TokenKind::BangEqual:
        case TokenKind::Less:
        case TokenKind::LessEqual:
        case TokenKind::Greater:
        case TokenKind::GreaterEqual:
        case TokenKind::AndAnd:
        case TokenKind::OrOr: return {TypeKind::Bool};
        default: break;
    }
    if (op == TokenKind::Plus && (l.kind == TypeKind::String || r.kind == TypeKind::String)) {
        return {TypeKind::String};
    }
    if (op == TokenKind::Star) {
        if (l.kind == TypeKind::Quat) {
            return r.kind == TypeKind::Vec3 ? TypeRef{TypeKind::Vec3} : TypeRef{TypeKind::Quat};
        }
        if (IsVectorLike(r.kind) && IsNumber(l.kind)) {
            return r;
        }
    }
    if (IsVectorLike(l.kind)) {
        return l;
    }
    if (IsNumber(l.kind) && IsNumber(r.kind)) {
        return (l.kind == TypeKind::Float || r.kind == TypeKind::Float) ? TypeRef{TypeKind::Float}
                                                                       : TypeRef{TypeKind::Int};
    }
    return {};
}

std::string Trim(std::string_view s) {
    size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    size_t last = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(first, last - first + 1));
}

// 이름 안에 query 가 대소문자 무시로 들어가는가
bool ContainsIgnoreCase(std::string_view name, std::string_view query) {
    if (query.empty()) {
        return true;
    }
    auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    for (size_t i = 0; i + query.size() <= name.size(); i++) {
        bool ok = true;
        for (size_t j = 0; j < query.size() && ok; j++) {
            ok = lower(name[i + j]) == lower(query[j]);
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::string TypeName(const TypeRef& type) {
    auto qualified = [&](const std::string& name) {
        if (name.empty()) {
            return std::string("?");
        }
        return type.qualifier.empty() ? name : type.qualifier + "." + name;
    };
    switch (type.kind) {
        case TypeKind::Record:
        case TypeKind::Enum:
        case TypeKind::EnumName:
        case TypeKind::NamespaceName: return qualified(type.name);
        case TypeKind::ConstArray:
            return (type.element == TypeKind::Record || type.element == TypeKind::Enum ? qualified(type.name)
                                                                                      : KindName(type.element)) +
                   std::string("[]");
        default: return KindName(type.kind);
    }
}

// ---- Binder: 선언 모으기 -------------------------------------------------------------------------------------------

int Binder::NewSymbol(SymbolKind kind, const Token& name, int parent) {
    if (name.kind != TokenKind::Identifier) {
        return -1;
    }
    Symbol s;
    s.kind = kind;
    s.name = std::string(name.text);
    s.file = file_;
    s.pos = TokenStart(name);
    s.length = CodepointLength(name.text);
    s.extent = {s.pos, TokenEnd(name)};
    s.parent = parent;
    s.doc = LeadingDoc(s.pos);
    p_.symbols_.push_back(std::move(s));
    int id = static_cast<int>(p_.symbols_.size() - 1);
    f_->declared.push_back(id);
    return id;
}

void Binder::Occ(const Token& token, int symbol, bool declaration) {
    if (!record_ || symbol < 0 || token.kind != TokenKind::Identifier) {
        return;
    }
    f_->occurrences.push_back({TokenStart(token), CodepointLength(token.text), symbol, declaration});
}

// 이벤트는 선언이 없다. 처음 본 이름으로 심볼을 만들고 같은 이름의 on·ignore 가 그것을 가리킨다
int Binder::EventSymbol(const Token& name) {
    if (name.kind != TokenKind::Identifier) {
        return -1;
    }
    auto it = p_.events_.find(name.text);
    if (it != p_.events_.end()) {
        return it->second;
    }
    Symbol s;
    s.kind = SymbolKind::Event;
    s.name = std::string(name.text);
    p_.symbols_.push_back(std::move(s));
    int id = static_cast<int>(p_.symbols_.size() - 1);
    p_.events_.emplace(std::string(name.text), id);
    return id;
}

void Binder::RegisterTopLevel(int id, const Stmt& stmt) {
    Symbol& s = p_.symbols_[id];
    s.isPrivate = stmt.isPrivate;
    s.isOverride = stmt.isOverride;
    if (stmt.isPrivate) {
        p_.filePrivates_[file_].emplace(s.name, id);
        return;
    }
    if (f_ && !f_->ns.empty()) {
        s.ns = f_->ns;
    }
    if (stmt.isOverride) {
        // override 는 이름 표에 넣지 않는다. 대상에 잇기는 타입을 푼 뒤 LinkOverrides 가 이 순서대로 한다
        overrideDecls_.push_back(id);
        return;
    }
    (s.ns.empty() ? p_.globals_ : p_.nsGlobals_[s.ns]).emplace(s.name, id);
}

namespace {

// 컴파일러가 덮어쓰기에서 보는 타입 같음(SameResolvedType). 이름 타입은 둘 다 풀었으면 같은 선언인지, 하나라도 못 풀었으면
// 적은 이름이 같은지 본다
bool SameType(const TypeRef& a, const TypeRef& b) {
    if ((a.kind == TypeKind::ConstArray) != (b.kind == TypeKind::ConstArray)) {
        return false;
    }
    const TypeKind ka = a.kind == TypeKind::ConstArray ? a.element : a.kind;
    const TypeKind kb = b.kind == TypeKind::ConstArray ? b.element : b.kind;
    auto named = [](TypeKind k) { return k == TypeKind::Record || k == TypeKind::Enum; };
    if (named(ka) && named(kb)) {
        if (a.symbol >= 0 && b.symbol >= 0) {
            return a.symbol == b.symbol;
        }
        return a.name == b.name && a.qualifier == b.qualifier;
    }
    return ka == kb;
}

// 덮어쓰는 선언의 타입이 덮어쓰이는 선언과 맞는가. 필드·상수는 타입, 함수는 반환·인자 타입이고 상태·script 는 보지 않는다
bool SameDeclType(const Symbol& base, const Symbol& over) {
    switch (base.kind) {
        case SymbolKind::Function:
        case SymbolKind::Method:
            if (!SameType(base.type, over.type) || base.paramTypes.size() != over.paramTypes.size()) {
                return false;
            }
            for (size_t i = 0; i < base.paramTypes.size(); i++) {
                if (!SameType(base.paramTypes[i], over.paramTypes[i])) {
                    return false;
                }
            }
            return true;
        case SymbolKind::Field:
        case SymbolKind::Const:
        case SymbolKind::ConstArray: return SameType(base.type, over.type);
        default: return true;
    }
}

}  // namespace

void Binder::LinkOverrides() {
    LinkTopLevelOverrides();
    // 핸들러는 이름이 없고 시그널은 덮어쓰지 않아 뺀다
    std::map<int, std::vector<int>> body;
    for (int id = 0; id < static_cast<int>(p_.symbols_.size()); id++) {
        const Symbol& m = p_.symbols_[id];
        switch (m.kind) {
            case SymbolKind::Field:
            case SymbolKind::Method:
            case SymbolKind::State:
            case SymbolKind::Const:
            case SymbolKind::ConstArray:
                if (m.parent >= 0 && p_.symbols_[m.parent].kind == SymbolKind::Script) {
                    body[m.parent].push_back(id);
                }
                break;
            default: break;
        }
    }
    for (int id = 0; id < static_cast<int>(p_.symbols_.size()); id++) {
        const Symbol& s = p_.symbols_[id];
        if (s.kind == SymbolKind::Script && s.file >= 0 && !s.isOverride) {
            LinkScriptMembers(id, body);
        }
    }
    // 같은 자리 묶음을 맨 위 멤버 아래로 모은다. 링크는 늘 앞 층을 가리켜 돌지 않는다
    for (const auto& [member, base] : p_.slotBase_) {
        int top = base;
        for (auto it = p_.slotBase_.find(top); it != p_.slotBase_.end(); it = p_.slotBase_.find(top)) {
            top = it->second;
        }
        p_.slotGroups_[top].push_back(member);
    }
}

// 컴파일러(Compiler.cpp 의 override 수집)처럼 레이어 오름차순으로 같은 네임스페이스의 같은 종류·같은 이름 공용 선언(뿌리)에 잇는다.
// override 는 이름 표에 없어 체인(레이어 2 → 1 → 기본)도 모두 뿌리에 이어진다. 마지막으로 이은 레이어보다 높아야 하고(같은 레이어의
// 둘째 override 는 오류다) 함수·상수·상수 배열은 타입도 같아야 한다. override script 에 상속을 적으면 오류라 잇지 않는다
void Binder::LinkTopLevelOverrides() {
    std::map<int, int> lastLayer;  // 뿌리 → 마지막으로 이은 레이어
    for (int id : overrideDecls_) {
        const Symbol& s = p_.symbols_[id];
        const std::map<std::string, int, std::less<>>* table = &p_.globals_;
        if (!s.ns.empty()) {
            auto ns = p_.nsGlobals_.find(s.ns);
            if (ns == p_.nsGlobals_.end()) {
                continue;
            }
            table = &ns->second;
        }
        auto it = table->find(s.name);
        if (it == table->end() || s.file < 0) {
            continue;
        }
        const int rootId = it->second;
        const Symbol& root = p_.symbols_[rootId];
        if (root.kind != s.kind || root.file < 0 || (s.kind == SymbolKind::Script && !s.valueText.empty())) {
            continue;
        }
        auto last = lastLayer.try_emplace(rootId, p_.files_[root.file]->layer).first;
        const int layer = p_.files_[s.file]->layer;
        if (layer <= last->second || !SameDeclType(root, s)) {
            continue;
        }
        last->second = layer;
        p_.overrideTarget_[id] = rootId;
        p_.overrides_[rootId].push_back(id);
        if (s.kind == SymbolKind::Script) {
            p_.scriptBase_[id] = rootId;
        }
    }
}

// 컴파일러(CompilerScript.cpp 의 MergeScript)처럼 뿌리 조상부터 스크립트마다 그 override script 패치를 레이어 순서로 겹쳐 쌓으며,
// 같은 자리(SameSlot: 필드·함수·상태는 종류와 이름, 상수·상수 배열은 패치 층에서만 이름)인 앞 층 멤버를 덮어쓰는 멤버를 잇는다.
// 타입이 다르면 컴파일러가 그 멤버를 버리므로 잇지도 자리를 차지하지도 않는다. 같은 층 안의 겹침은 잇지 않는다(중복 오류).
// 조상을 못 찾거나 상속이 돌면 컴파일러처럼 펼치지 않는다. 조상의 층은 자손마다 다시 펼치지만 앞 층이 같아 같은 링크가 나온다
void Binder::LinkScriptMembers(int script, const std::map<int, std::vector<int>>& body) {
    std::vector<int> chain{script};
    for (;;) {
        auto base = p_.scriptBase_.find(chain.back());
        if (base == p_.scriptBase_.end()) {
            if (!p_.symbols_[chain.back()].valueText.empty()) {
                return;  // 적은 조상이 없다
            }
            break;
        }
        if (std::find(chain.begin(), chain.end(), base->second) != chain.end()) {
            return;  // 상속이 돈다
        }
        chain.push_back(base->second);
    }
    std::reverse(chain.begin(), chain.end());

    struct Layer {
        int decl;
        bool patch;
        size_t owner;  // 이 층이 속한 스크립트의 첫(원래 선언) 층 번호
    };
    std::vector<Layer> layers;
    for (int node : chain) {
        const size_t owner = layers.size();
        layers.push_back({node, false, owner});
        if (auto patches = p_.overrides_.find(node); patches != p_.overrides_.end()) {
            for (int patch : patches->second) {
                layers.push_back({patch, true, owner});
            }
        }
    }

    struct Slot {
        int member;
        size_t layer;
    };
    std::vector<Slot> merged;
    for (size_t layer = 0; layer < layers.size(); layer++) {
        auto members = body.find(layers[layer].decl);
        if (members == body.end()) {
            continue;
        }
        for (int id : members->second) {
            const Symbol& m = p_.symbols_[id];
            const bool byName = m.kind == SymbolKind::Field || m.kind == SymbolKind::Method || m.kind == SymbolKind::State ||
                                layers[layer].patch;
            size_t slot = merged.size();
            for (size_t i = 0; byName && i < merged.size(); i++) {
                const Symbol& occupant = p_.symbols_[merged[i].member];
                if (merged[i].layer < layer && occupant.kind == m.kind && occupant.name == m.name) {
                    slot = i;
                    break;
                }
            }
            if (slot == merged.size()) {
                merged.push_back({id, layer});
                continue;
            }
            if (!SameDeclType(p_.symbols_[merged[slot].member], m)) {
                continue;
            }
            p_.slotBase_[id] = merged[slot].member;
            if (layers[layer].patch && merged[slot].layer >= layers[layer].owner) {
                p_.patchedBy_[merged[slot].member] = id;
            }
            merged[slot] = {id, layer};
        }
    }
}

TypeRef Binder::TypeFromToken(const Token& token, bool array, const Token& qualifier) const {
    TypeRef t = token.kind == TokenKind::Identifier
                    ? TypeRef{TypeKind::Record, std::string(token.text), TypeKind::Unknown, -1,
                              std::string(qualifier.text)}
                    : TypeFromKeyword(token.kind);
    if (array) {
        t = {TypeKind::ConstArray, t.name, t.kind, t.symbol, t.qualifier};
    }
    FixType(t);
    return t;
}

// 선언을 다 모은 뒤 이름으로 적은 타입이 enum 인지 record 인지 정한다
void Binder::FixType(TypeRef& type) const {
    auto fix = [&](TypeKind& kind, const std::string& name, const std::string& qualifier, int& symbol) {
        if (kind != TypeKind::Record || name.empty()) {
            return;
        }
        int id = LookupType(name, qualifier);
        symbol = id;
        if (id >= 0 && (p_.symbols_[id].kind == SymbolKind::Enum || p_.symbols_[id].kind == SymbolKind::HostEnum)) {
            kind = TypeKind::Enum;
        }
    };
    fix(type.kind, type.name, type.qualifier, type.symbol);
    if (type.kind == TypeKind::ConstArray) {
        fix(type.element, type.name, type.qualifier, type.symbol);
    }
}

TypeRef Binder::TypeOcc(const Token& token, bool array, const Token& qualifier) {
    if (!qualifier.text.empty()) {
        Occ(qualifier, LookupNamespace(qualifier.text));
    }
    if (token.kind == TokenKind::Identifier) {
        Occ(token, LookupType(token.text, qualifier.text));
    }
    return TypeFromToken(token, array, qualifier);
}

void Binder::DeclareHost() {
    const Host& host = *p_.host_;
    for (size_t i = 0; i < host.Size(); i++) {
        const HostFunction& fn = host.At(static_cast<int>(i));
        Symbol s;
        s.kind = fn.property ? SymbolKind::HostProperty : SymbolKind::HostFunction;
        s.name = fn.name;
        s.host = &fn;
        s.variadic = fn.variadic;
        s.waits = fn.waits;
        s.objectMember = fn.objectMember;
        s.formatParam = fn.formatParam;
        s.type = fn.returns ? FromHostType(*fn.returns) : TypeRef{TypeKind::Void};
        for (size_t j = fn.objectMember ? 1 : 0; j < fn.params.size(); j++) {
            s.paramTypes.push_back(FromHostType(fn.params[j]));
        }
        if (fn.paramNames.size() == s.paramTypes.size()) {
            s.paramNames = fn.paramNames;
        }
        p_.symbols_.push_back(std::move(s));
        int id = static_cast<int>(p_.symbols_.size() - 1);
        (fn.objectMember ? p_.hostObject_ : p_.hostGlobal_).emplace(fn.name, id);
    }
    for (const HostEnum& e : host.Enums()) {
        Symbol s;
        s.kind = SymbolKind::HostEnum;
        s.name = e.name;
        s.type = {TypeKind::EnumName, e.name};
        p_.symbols_.push_back(std::move(s));
        int eid = static_cast<int>(p_.symbols_.size() - 1);
        p_.hostGlobal_.emplace(e.name, eid);
        for (const auto& [memberName, value] : e.members) {
            Symbol m;
            m.kind = SymbolKind::HostEnumMember;
            m.name = memberName;
            m.parent = eid;
            m.type = {TypeKind::Enum, e.name};
            m.hasValue = true;
            m.value = value;
            p_.symbols_.push_back(std::move(m));
            p_.members_[eid].emplace(memberName, static_cast<int>(p_.symbols_.size() - 1));
        }
    }
    auto builtin = [&](std::string name, TypeRef type, std::string doc) {
        Symbol s;
        s.kind = SymbolKind::Builtin;
        s.name = std::move(name);
        s.type = std::move(type);
        s.doc = std::move(doc);
        p_.symbols_.push_back(std::move(s));
        return static_cast<int>(p_.symbols_.size() - 1);
    };
    p_.builtins_.emplace(std::string(kTickRateName),
                         builtin(std::string(kTickRateName), {TypeKind::Int},
                                 "초당 틱 수(언어 내장 상수). 초 리터럴(`0.5s`)을 틱으로 바꿀 때와 같은 값이다."));
    int seconds = builtin(std::string(kSecondsName), {TypeKind::Float},
                          "틱 수를 초로 바꾼다(언어 내장). `거리 / Seconds(틱)` 은 그 틱 동안 그 거리를 가는 초당 속도다.");
    p_.symbols_[seconds].paramTypes = {{TypeKind::Int}};
    p_.symbols_[seconds].paramNames = {"ticks"};
    p_.builtins_.emplace(std::string(kSecondsName), seconds);
    p_.lengthSymbol_ = builtin("Length", {TypeKind::Int}, "상수 배열의 원소 수.");

    const std::pair<TypeKind, const char*> valueTypes[] = {
        {TypeKind::Vec2, "xy"}, {TypeKind::Vec3, "xyz"}, {TypeKind::Vec4, "xyzw"}, {TypeKind::Quat, "xyzw"},
        {TypeKind::Color, "rgba"}};
    for (const auto& [kind, members] : valueTypes) {
        for (const char* c = members; *c; c++) {
            Symbol s;
            s.kind = SymbolKind::ValueMember;
            s.name = std::string(1, *c);
            s.type = {TypeKind::Float};
            s.valueText = KindName(kind);
            p_.symbols_.push_back(std::move(s));
            p_.valueMembers_[kind].push_back(static_cast<int>(p_.symbols_.size() - 1));
        }
    }
}

int Binder::DeclareFunction(const Stmt& stmt, SymbolKind kind, int parent) {
    int id = NewSymbol(kind, stmt.name, parent);
    if (id < 0) {
        return -1;
    }
    Symbol& s = p_.symbols_[id];
    s.type = TypeFromToken(stmt.token, stmt.arrayType, stmt.typeQualifier);
    s.extent = ExtentFrom(stmt.token);
    for (const Param& param : stmt.params) {
        s.paramTypes.push_back(TypeFromToken(param.type, param.array, param.typeQualifier));
        s.paramNames.emplace_back(param.name.text);
    }
    declOf_[&stmt] = id;
    return id;
}

int Binder::DeclareHandler(const Stmt& stmt, int parent) {
    Symbol s;
    s.kind = SymbolKind::Handler;
    s.name = stmt.token.kind == TokenKind::KwOn ? "on " + std::string(stmt.name.text) : std::string(stmt.token.text);
    s.file = file_;
    const Token& selection = stmt.token.kind == TokenKind::KwOn ? stmt.name : stmt.token;
    s.pos = TokenStart(selection);
    s.length = CodepointLength(selection.text);
    s.extent = ExtentFrom(stmt.token);
    s.parent = parent;
    for (const Param& param : stmt.params) {
        s.paramTypes.push_back(TypeFromToken(param.type, param.array, param.typeQualifier));
        s.paramNames.emplace_back(param.name.text);
    }
    p_.symbols_.push_back(std::move(s));
    int id = static_cast<int>(p_.symbols_.size() - 1);
    f_->declared.push_back(id);
    declOf_[&stmt] = id;
    return id;
}

void Binder::DeclareScript(const Stmt& stmt) {
    int sid = NewSymbol(SymbolKind::Script, stmt.name, -1);
    if (sid < 0) {
        return;
    }
    p_.symbols_[sid].extent = ExtentFrom(stmt.token);
    if (!stmt.base.text.empty()) {
        p_.symbols_[sid].valueText =
            stmt.baseQualifier.text.empty()
                ? std::string(stmt.base.text)
                : std::string(stmt.baseQualifier.text) + "." + std::string(stmt.base.text);
    }
    declOf_[&stmt] = sid;
    scriptStmtOf_[sid] = &stmt;
    RegisterTopLevel(sid, stmt);
    f_->outline.push_back(sid);
    auto& members = p_.members_[sid];
    for (const StmtPtr& member : stmt.body) {
        int id = -1;
        switch (member->kind) {
            case StmtKind::Var:
            case StmtKind::Const:
            case StmtKind::ConstArray: {
                SymbolKind kind = member->kind == StmtKind::Var     ? SymbolKind::Field
                                  : member->kind == StmtKind::Const ? SymbolKind::Const
                                                                    : SymbolKind::ConstArray;
                id = NewSymbol(kind, member->name, sid);
                if (id >= 0) {
                    Symbol& s = p_.symbols_[id];
                    s.type = TypeFromToken(member->token, member->arrayType, member->typeQualifier);
                    if (kind == SymbolKind::ConstArray) {
                        s.type = {TypeKind::ConstArray, s.type.name, s.type.kind, s.type.symbol, s.type.qualifier};
                        s.valueText = std::to_string(member->cases.size());
                    } else {
                        s.valueText = InitializerText(member->name);
                    }
                    s.extent = ExtentFrom(member->token);
                }
                break;
            }
            case StmtKind::Function: id = DeclareFunction(*member, SymbolKind::Method, sid); break;
            case StmtKind::Signal:
                id = NewSymbol(SymbolKind::Signal, member->name, sid);
                if (id >= 0) {
                    p_.symbols_[id].extent = ExtentFrom(member->token);
                }
                break;
            case StmtKind::State: {
                int st = NewSymbol(SymbolKind::State, member->name, sid);
                if (st < 0) {
                    break;
                }
                p_.symbols_[st].initial = member->token.kind == TokenKind::KwInitial;
                p_.symbols_[st].extent = ExtentFrom(member->token);
                p_.states_[sid].emplace(p_.symbols_[st].name, st);
                declOf_[member.get()] = st;
                for (const StmtPtr& h : member->body) {
                    if (h->kind == StmtKind::Handler) {
                        DeclareHandler(*h, st);
                    }
                }
                continue;
            }
            case StmtKind::Handler: DeclareHandler(*member, sid); continue;
            default: continue;
        }
        if (id >= 0) {
            declOf_[member.get()] = id;
            members.emplace(p_.symbols_[id].name, id);
        }
    }
}

void Binder::DeclareEnum(const Stmt& stmt) {
    int eid = NewSymbol(SymbolKind::Enum, stmt.name, -1);
    if (eid < 0) {
        return;
    }
    p_.symbols_[eid].type = {TypeKind::EnumName, p_.symbols_[eid].name, TypeKind::Unknown, eid};
    p_.symbols_[eid].extent = ExtentFrom(stmt.token);
    declOf_[&stmt] = eid;
    RegisterTopLevel(eid, stmt);
    f_->outline.push_back(eid);
    // 초기값이 정수 리터럴(또는 그 부호 바꿈)이면 값을 알고, 없으면 앞 값 + 1 이다. 그 밖의 상수식 뒤로는 값을 모른다
    bool known = true;
    int64_t next = 0;
    for (const StmtPtr& member : stmt.body) {
        int id = NewSymbol(SymbolKind::EnumMember, member->name, eid);
        if (id < 0) {
            continue;
        }
        Symbol& m = p_.symbols_[id];
        m.type = {TypeKind::Enum, p_.symbols_[eid].name, TypeKind::Unknown, eid};
        if (const Expr* v = member->value.get()) {
            if (v->kind == ExprKind::Int) {
                known = true;
                next = v->intValue;
            } else if (v->kind == ExprKind::Unary && v->token.kind == TokenKind::Minus && v->left &&
                       v->left->kind == ExprKind::Int) {
                known = true;
                next = -v->left->intValue;
            } else {
                known = false;
                m.valueText = InitializerText(member->name);
            }
        }
        if (known) {
            m.hasValue = true;
            m.value = next;
        }
        next++;
        declOf_[member.get()] = id;
        p_.members_[eid].emplace(m.name, id);
    }
}

void Binder::DeclareRecord(const Stmt& stmt) {
    int rid = NewSymbol(SymbolKind::Record, stmt.name, -1);
    if (rid < 0) {
        return;
    }
    p_.symbols_[rid].extent = ExtentFrom(stmt.token);
    declOf_[&stmt] = rid;
    RegisterTopLevel(rid, stmt);
    f_->outline.push_back(rid);
    for (const Param& field : stmt.params) {
        int id = NewSymbol(SymbolKind::RecordField, field.name, rid);
        if (id < 0) {
            continue;
        }
        p_.symbols_[id].type = TypeFromToken(field.type, false, field.typeQualifier);
        p_.symbols_[rid].paramTypes.push_back(p_.symbols_[id].type);
        p_.symbols_[rid].paramNames.push_back(p_.symbols_[id].name);
        p_.members_[rid].emplace(p_.symbols_[id].name, id);
    }
}

void Binder::DeclareFile(int file) {
    file_ = file;
    f_ = p_.files_[file].get();
    for (const StmtPtr& stmt : f_->ast) {
        if (stmt->kind == StmtKind::Namespace && stmt->name.kind == TokenKind::Identifier) {
            f_->ns = std::string(stmt->name.text);
            auto it = p_.namespaces_.find(f_->ns);
            if (it == p_.namespaces_.end()) {
                int nid = NewSymbol(SymbolKind::Namespace, stmt->name, -1);
                if (nid >= 0) {
                    p_.symbols_[nid].extent = ExtentFrom(stmt->token);
                    p_.namespaces_.emplace(f_->ns, nid);
                    declOf_[stmt.get()] = nid;
                }
            } else {
                declOf_[stmt.get()] = it->second;
            }
            break;
        }
    }
    for (const StmtPtr& stmt : f_->ast) {
        switch (stmt->kind) {
            case StmtKind::Function: {
                int id = DeclareFunction(*stmt, SymbolKind::Function, -1);
                if (id >= 0) {
                    RegisterTopLevel(id, *stmt);
                    f_->outline.push_back(id);
                }
                break;
            }
            case StmtKind::Script: DeclareScript(*stmt); break;
            case StmtKind::Enum: DeclareEnum(*stmt); break;
            case StmtKind::Record: DeclareRecord(*stmt); break;
            case StmtKind::Const:
            case StmtKind::ConstArray: {
                bool array = stmt->kind == StmtKind::ConstArray;
                int id = NewSymbol(array ? SymbolKind::ConstArray : SymbolKind::Const, stmt->name, -1);
                if (id < 0) {
                    break;
                }
                Symbol& s = p_.symbols_[id];
                s.type = TypeFromToken(stmt->token, false, stmt->typeQualifier);
                if (array) {
                    s.type = {TypeKind::ConstArray, s.type.name, s.type.kind, s.type.symbol, s.type.qualifier};
                    s.valueText = std::to_string(stmt->cases.size());
                } else {
                    s.valueText = InitializerText(stmt->name);
                }
                s.extent = ExtentFrom(stmt->token);
                declOf_[stmt.get()] = id;
                RegisterTopLevel(id, *stmt);
                f_->outline.push_back(id);
                break;
            }
            default: break;
        }
    }
}

void Binder::ResolveTypes() {
    for (Symbol& s : p_.symbols_) {
        if (s.file < 0) {
            continue;
        }
        file_ = s.file;
        f_ = p_.files_[s.file].get();
        FixType(s.type);
        for (TypeRef& t : s.paramTypes) {
            FixType(t);
        }
    }
    for (const auto& [sid, stmt] : scriptStmtOf_) {
        if (!stmt || stmt->base.text.empty()) {
            continue;
        }
        const Symbol& s = p_.symbols_[sid];
        if (s.file < 0) {
            continue;
        }
        file_ = s.file;
        f_ = p_.files_[s.file].get();
        if (int baseId = LookupScript(stmt->base.text, stmt->baseQualifier.text); baseId >= 0) {
            p_.scriptBase_[sid] = baseId;
        }
    }
}

// ---- Binder: 범위와 묶기 -------------------------------------------------------------------------------------------

void Binder::PushScope(ScopeKind kind, Range range, int owner) {
    localStack_.emplace_back();
    if (!record_) {
        return;
    }
    f_->scopes.push_back({range, kind, owner, {}});
    scopeStack_.push_back(static_cast<int>(f_->scopes.size() - 1));
}

void Binder::PopScope() {
    localStack_.pop_back();
    if (record_ && !scopeStack_.empty()) {
        scopeStack_.pop_back();
    }
}

int Binder::DeclareLocal(SymbolKind kind, const Token& name, TypeRef type, const Stmt* decl) {
    int id = NewSymbol(kind, name, body_);
    if (id < 0) {
        return -1;
    }
    FixType(type);
    Symbol& s = p_.symbols_[id];
    s.type = std::move(type);
    if (decl) {
        s.extent = ExtentFrom(decl->token);
        if (decl->kind == StmtKind::Var || decl->kind == StmtKind::Const) {
            s.valueText = InitializerText(name);
        } else if (decl->kind == StmtKind::ConstArray) {
            s.valueText = std::to_string(decl->cases.size());
        }
    }
    if (!localStack_.empty()) {
        localStack_.back().push_back(id);
    }
    if (!scopeStack_.empty()) {
        f_->scopes[scopeStack_.back()].locals.push_back(id);
    }
    Occ(name, id, true);
    return id;
}

void Binder::BindFile(int file) {
    file_ = file;
    f_ = p_.files_[file].get();
    record_ = true;
    script_ = state_ = body_ = -1;
    Position end = f_->tokens.empty() ? Position{1, 1} : TokenStart(f_->tokens.back());
    PushScope(ScopeKind::File, {{1, 1}, {end.line + 1, 1}}, -1);
    for (const StmtPtr& stmt : f_->ast) {
        BindTop(*stmt);
    }
    PopScope();
    std::stable_sort(f_->occurrences.begin(), f_->occurrences.end(),
                     [](const Occurrence& a, const Occurrence& b) { return a.pos < b.pos; });
}

void Binder::BindTop(const Stmt& stmt) {
    auto decl = declOf_.find(&stmt);
    int id = decl == declOf_.end() ? -1 : decl->second;
    switch (stmt.kind) {
        case StmtKind::Namespace:
            Occ(stmt.name, id, true);
            return;
        case StmtKind::Function: BindFunction(stmt); return;
        case StmtKind::Script: BindScript(stmt); return;
        case StmtKind::Enum: {
            Occ(stmt.name, id, true);
            for (const StmtPtr& member : stmt.body) {
                auto m = declOf_.find(member.get());
                Occ(member->name, m == declOf_.end() ? -1 : m->second, true);
                if (member->value) {
                    BindExpr(*member->value);
                }
            }
            return;
        }
        case StmtKind::Record: {
            Occ(stmt.name, id, true);
            for (const Param& field : stmt.params) {
                TypeOcc(field.type, false, field.typeQualifier);
                Occ(field.name,
                    id >= 0 ? LookupMember({TypeKind::Record, p_.symbols_[id].name, TypeKind::Unknown, id},
                                           field.name.text)
                            : -1,
                    true);
            }
            return;
        }
        case StmtKind::Const:
        case StmtKind::ConstArray: {
            TypeOcc(stmt.token, false, stmt.typeQualifier);
            Occ(stmt.name, id, true);
            if (id < 0) {
                return;
            }
            TypeRef element = p_.symbols_[id].type;
            if (stmt.kind == StmtKind::ConstArray) {
                element = {element.element, element.name, TypeKind::Unknown, element.symbol, element.qualifier};
                for (const ExprPtr& item : stmt.cases) {
                    if (item) {
                        BindExpr(*item, &element);
                    }
                }
            } else if (stmt.value) {
                BindExpr(*stmt.value, &element);
            }
            return;
        }
        default: BindStmt(stmt); return;
    }
}

void Binder::BindScript(const Stmt& stmt) {
    auto decl = declOf_.find(&stmt);
    if (decl == declOf_.end()) {
        return;
    }
    int sid = decl->second;
    Occ(stmt.name, sid, true);
    if (!stmt.baseQualifier.text.empty()) {
        Occ(stmt.baseQualifier, LookupNamespace(stmt.baseQualifier.text));
    }
    if (!stmt.base.text.empty()) {
        auto base = p_.scriptBase_.find(sid);
        Occ(stmt.base, base == p_.scriptBase_.end() ? -1 : base->second);
    }
    script_ = sid;
    PushScope(ScopeKind::Script, BraceRange(stmt.token), sid);
    for (const StmtPtr& member : stmt.body) {
        auto m = declOf_.find(member.get());
        int mid = m == declOf_.end() ? -1 : m->second;
        switch (member->kind) {
            case StmtKind::Var:
            case StmtKind::Const:
            case StmtKind::ConstArray: {
                TypeOcc(member->token, member->arrayType, member->typeQualifier);
                Occ(member->name, mid, true);
                if (mid < 0) {
                    break;
                }
                TypeRef expected = p_.symbols_[mid].type;
                if (member->kind == StmtKind::ConstArray) {
                    expected = {expected.element, expected.name, TypeKind::Unknown, expected.symbol, expected.qualifier};
                    for (const ExprPtr& item : member->cases) {
                        if (item) {
                            BindExpr(*item, &expected);
                        }
                    }
                } else if (member->value) {
                    BindExpr(*member->value, &expected);
                }
                break;
            }
            case StmtKind::Function: BindFunction(*member); break;
            case StmtKind::Signal: Occ(member->name, mid, true); break;
            case StmtKind::State: {
                Occ(member->name, mid, true);
                state_ = mid;
                PushScope(ScopeKind::State, BraceRange(member->token), mid);
                for (const StmtPtr& h : member->body) {
                    if (h->kind == StmtKind::Handler) {
                        BindHandler(*h);
                    } else if (h->kind == StmtKind::Ignore) {
                        for (const Token& name : h->names) {
                            Occ(name, EventSymbol(name));
                        }
                    }
                }
                PopScope();
                state_ = -1;
                break;
            }
            case StmtKind::Handler: BindHandler(*member); break;
            default: break;
        }
    }
    PopScope();
    script_ = -1;
}

void Binder::BindFunction(const Stmt& stmt) {
    auto decl = declOf_.find(&stmt);
    int id = decl == declOf_.end() ? -1 : decl->second;
    TypeOcc(stmt.token, stmt.arrayType, stmt.typeQualifier);
    Occ(stmt.name, id, true);
    int saved = body_;
    body_ = id;
    PushScope(ScopeKind::Body, stmt.branch ? BraceRange(stmt.branch->token) : Range{}, id);
    for (const Param& param : stmt.params) {
        DeclareLocal(SymbolKind::Param, param.name, TypeOcc(param.type, param.array, param.typeQualifier), nullptr);
    }
    if (stmt.branch) {
        BindStmt(*stmt.branch);
    }
    PopScope();
    body_ = saved;
}

void Binder::BindHandler(const Stmt& stmt) {
    auto decl = declOf_.find(&stmt);
    int id = decl == declOf_.end() ? -1 : decl->second;
    if (stmt.token.kind == TokenKind::KwOn) {
        Occ(stmt.name, EventSymbol(stmt.name));
    }
    int saved = body_;
    body_ = id;
    PushScope(ScopeKind::Body, stmt.branch ? BraceRange(stmt.branch->token) : Range{}, id);
    for (const Param& param : stmt.params) {
        DeclareLocal(SymbolKind::Param, param.name, TypeOcc(param.type, param.array, param.typeQualifier), nullptr);
    }
    if (stmt.branch) {
        BindStmt(*stmt.branch);
    }
    PopScope();
    body_ = saved;
}

void Binder::BindStmt(const Stmt& s) {
    switch (s.kind) {
        case StmtKind::Expr:
        case StmtKind::Return:
        case StmtKind::Wait:
            if (s.value) {
                BindExpr(*s.value);
            }
            return;
        case StmtKind::Var: {
            TypeRef type = TypeOcc(s.token, s.arrayType, s.typeQualifier);
            TypeRef init;
            if (s.value) {
                init = BindExpr(*s.value, type.kind == TypeKind::Unknown ? nullptr : &type);
            }
            bool inferred = s.token.kind == TokenKind::KwVar;
            int id = DeclareLocal(SymbolKind::Local, s.name, inferred ? init : type, &s);
            if (id >= 0) {
                p_.symbols_[id].inferred = inferred;
            }
            return;
        }
        case StmtKind::Const: {
            TypeRef type = TypeOcc(s.token, false, s.typeQualifier);
            if (s.value) {
                BindExpr(*s.value, &type);
            }
            DeclareLocal(SymbolKind::Const, s.name, type, &s);
            return;
        }
        case StmtKind::ConstArray: {
            TypeRef element = TypeOcc(s.token, false, s.typeQualifier);
            for (const ExprPtr& item : s.cases) {
                if (item) {
                    BindExpr(*item, &element);
                }
            }
            DeclareLocal(SymbolKind::ConstArray, s.name,
                         {TypeKind::ConstArray, element.name, element.kind, element.symbol, element.qualifier}, &s);
            return;
        }
        case StmtKind::Assign:
        case StmtKind::Increment:
            if (s.target) {
                BindExpr(*s.target);
            }
            if (s.value) {
                BindExpr(*s.value);
            }
            return;
        case StmtKind::Block:
            PushScope(ScopeKind::Block, BraceRange(s.token), body_);
            for (const StmtPtr& child : s.body) {
                if (child) {
                    BindStmt(*child);
                }
            }
            PopScope();
            return;
        case StmtKind::If:
        case StmtKind::While:
        case StmtKind::Watch:
            if (s.value) {
                BindExpr(*s.value);
            }
            if (s.branch) {
                BindStmt(*s.branch);
            }
            if (s.elseBranch) {
                BindStmt(*s.elseBranch);
            }
            return;
        case StmtKind::For:
            PushScope(ScopeKind::Block, ForRange(s.token), body_);
            if (s.init) {
                BindStmt(*s.init);
            }
            if (s.value) {
                BindExpr(*s.value);
            }
            if (s.step) {
                BindStmt(*s.step);
            }
            if (s.branch) {
                BindStmt(*s.branch);
            }
            PopScope();
            return;
        case StmtKind::Switch:
            if (s.value) {
                BindExpr(*s.value);
            }
            PushScope(ScopeKind::Block, BraceRange(s.token), body_);
            for (const StmtPtr& section : s.body) {
                for (const ExprPtr& label : section->cases) {
                    if (label) {
                        BindExpr(*label);
                    }
                }
                for (const StmtPtr& child : section->body) {
                    if (child) {
                        BindStmt(*child);
                    }
                }
            }
            PopScope();
            return;
        case StmtKind::Track:
        case StmtKind::Defer:
            if (s.branch) {
                BindStmt(*s.branch);
            }
            return;
        case StmtKind::Go: Occ(s.name, LookupState(s.name.text)); return;
        case StmtKind::Emit: Occ(s.name, LookupScriptMember(s.name.text)); return;
        default: return;
    }
}

TypeRef Binder::ValueType(int symbol) const {
    if (symbol < 0) {
        return {};
    }
    const Symbol& s = p_.symbols_[symbol];
    switch (s.kind) {
        case SymbolKind::Namespace: return {TypeKind::NamespaceName, s.name, TypeKind::Unknown, symbol};
        case SymbolKind::Enum:
        case SymbolKind::HostEnum: return {TypeKind::EnumName, s.name, TypeKind::Unknown, symbol};
        case SymbolKind::Function:
        case SymbolKind::Method:
        case SymbolKind::HostFunction:
        case SymbolKind::Signal:
        case SymbolKind::Script:
        case SymbolKind::Record: return {};
        case SymbolKind::Builtin: return s.paramTypes.empty() ? s.type : TypeRef{};
        default: return s.type;
    }
}

TypeRef Binder::BindExpr(const Expr& e, const TypeRef* expected) {
    switch (e.kind) {
        case ExprKind::Int:
        case ExprKind::Seconds: return {TypeKind::Int};
        case ExprKind::Float: return {TypeKind::Float};
        case ExprKind::String: return {TypeKind::String};
        case ExprKind::True:
        case ExprKind::False: return {TypeKind::Bool};
        case ExprKind::Nil: return {TypeKind::Nil};
        case ExprKind::Self: return {TypeKind::Object};
        case ExprKind::IsState: Occ(e.token, LookupState(e.token.text)); return {TypeKind::Bool};
        case ExprKind::Name: {
            int id = LookupName(e.token.text);
            Occ(e.token, id);
            return ValueType(id);
        }
        case ExprKind::Unary: {
            TypeRef t = e.left ? BindExpr(*e.left) : TypeRef{};
            return e.token.kind == TokenKind::Bang ? TypeRef{TypeKind::Bool} : t;
        }
        case ExprKind::Binary: {
            TypeRef l = e.left ? BindExpr(*e.left) : TypeRef{};
            TypeRef r = e.right ? BindExpr(*e.right) : TypeRef{};
            return BinaryType(e.token.kind, l, r);
        }
        case ExprKind::Ternary: {
            if (e.left) {
                BindExpr(*e.left);
            }
            TypeRef a = e.right ? BindExpr(*e.right, expected) : TypeRef{};
            TypeRef b = e.third ? BindExpr(*e.third, expected) : TypeRef{};
            return Merge(a, b);
        }
        case ExprKind::Call: return BindCall(e);
        case ExprKind::Member: {
            TypeRef receiver = e.left ? BindReceiver(*e.left) : TypeRef{};
            int id = LookupMember(receiver, e.token.text);
            Occ(e.token, id);
            if (id < 0) {
                return {};
            }
            return receiver.kind == TypeKind::NamespaceName ? ValueType(id) : p_.symbols_[id].type;
        }
        case ExprKind::Index: {
            TypeRef array = e.left ? BindExpr(*e.left) : TypeRef{};
            if (e.right) {
                BindExpr(*e.right);
            }
            if (array.kind == TypeKind::ConstArray) {
                return {array.element, array.name, TypeKind::Unknown, array.symbol, array.qualifier};
            }
            return {};
        }
        case ExprKind::Wait:
            if (e.left) {
                BindExpr(*e.left);
            }
            if (e.right) {
                BindExpr(*e.right);
            }
            return {TypeKind::Bool};
        case ExprKind::Construct:
            for (const ExprPtr& arg : e.args) {
                if (arg) {
                    BindExpr(*arg);
                }
            }
            return TypeFromKeyword(e.token.kind);
        case ExprKind::RecordInit: return BindRecordInit(e, expected);
    }
    return {};
}

TypeRef Binder::BindCall(const Expr& e) {
    int id = -1;
    if (e.left && e.left->kind == ExprKind::Name) {
        id = LookupCallee(e.left->token.text);
        Occ(e.left->token, id);
    } else if (e.left && e.left->kind == ExprKind::Member) {
        TypeRef receiver = e.left->left ? BindReceiver(*e.left->left) : TypeRef{};
        id = LookupMember(receiver, e.left->token.text);
        Occ(e.left->token, id);
    } else if (e.left) {
        BindExpr(*e.left);
    }
    for (const ExprPtr& arg : e.args) {
        if (arg) {
            BindExpr(*arg);
        }
    }
    return id >= 0 ? p_.symbols_[id].type : TypeRef{};
}

// 점 앞 식. 이름 하나면 네임스페이스 가리기 규칙(LookupReceiver)으로 찾는다
TypeRef Binder::BindReceiver(const Expr& left) {
    if (left.kind != ExprKind::Name) {
        return BindExpr(left);
    }
    int id = LookupReceiver(left.token.text);
    Occ(left.token, id);
    return ValueType(id);
}

// 레코드 초기화의 이름 지정 필드는 기대 타입(상수 선언의 레코드)에서 찾는다. 위치 기반이면 필드 순서로 타입을 넘긴다
TypeRef Binder::BindRecordInit(const Expr& e, const TypeRef* expected) {
    int rid = -1;
    if (expected && expected->kind == TypeKind::Record) {
        rid = expected->symbol >= 0 ? expected->symbol : LookupType(expected->name, expected->qualifier);
    }
    const Symbol* rec = rid >= 0 && p_.symbols_[rid].kind == SymbolKind::Record ? &p_.symbols_[rid] : nullptr;
    bool named = e.fieldNames.size() == e.args.size();
    for (size_t i = 0; i < e.args.size(); i++) {
        TypeRef fieldType;
        if (rec && named) {
            int fid = LookupMember(*expected, e.fieldNames[i].text);
            Occ(e.fieldNames[i], fid);
            if (fid >= 0) {
                fieldType = p_.symbols_[fid].type;
            }
        } else if (rec && i < rec->paramTypes.size()) {
            fieldType = rec->paramTypes[i];
        }
        if (e.args[i]) {
            BindExpr(*e.args[i], fieldType.kind == TypeKind::Unknown ? nullptr : &fieldType);
        }
    }
    return rec ? *expected : TypeRef{};
}

// ---- Binder: 이름 찾기 -------------------------------------------------------------------------------------------

std::vector<int> Binder::ScriptChain() const {
    std::vector<int> chain;
    int s = script_;
    while (s >= 0 && chain.size() < 32 && std::find(chain.begin(), chain.end(), s) == chain.end()) {
        chain.push_back(s);
        // override script 패치는 그 스크립트 바로 뒤(높은 레이어부터)에 본다. 원래 선언에 있는 이름은 원래 선언으로 묶고,
        // 패치가 새로 더한 멤버만 패치에서 찾는다(컴파일러는 패치를 그 스크립트 위 층으로 겹쳐 자손도 물려받는다)
        if (auto patches = p_.overrides_.find(s); patches != p_.overrides_.end()) {
            for (auto it = patches->second.rbegin(); it != patches->second.rend(); ++it) {
                if (std::find(chain.begin(), chain.end(), *it) == chain.end()) {
                    chain.push_back(*it);
                }
            }
        }
        auto base = p_.scriptBase_.find(s);
        s = base == p_.scriptBase_.end() ? -1 : base->second;
    }
    return chain;
}

std::vector<int> Binder::VisibleLocals() const {
    std::vector<int> out;
    for (auto level = localStack_.rbegin(); level != localStack_.rend(); ++level) {
        for (auto it = level->rbegin(); it != level->rend(); ++it) {
            out.push_back(*it);
        }
    }
    return out;
}

int Binder::LookupLocal(std::string_view name) const {
    for (auto level = localStack_.rbegin(); level != localStack_.rend(); ++level) {
        for (auto it = level->rbegin(); it != level->rend(); ++it) {
            if (p_.symbols_[*it].name == name) {
                return *it;
            }
        }
    }
    return -1;
}

int Binder::LookupScriptMember(std::string_view name) const {
    for (int s : ScriptChain()) {
        auto members = p_.members_.find(s);
        if (members == p_.members_.end()) {
            continue;
        }
        auto it = members->second.find(name);
        if (it != members->second.end()) {
            return it->second;
        }
    }
    return -1;
}

int Binder::LookupState(std::string_view name) const {
    for (int s : ScriptChain()) {
        auto states = p_.states_.find(s);
        if (states == p_.states_.end()) {
            continue;
        }
        auto it = states->second.find(name);
        if (it != states->second.end()) {
            return it->second;
        }
    }
    return -1;
}

int Binder::LookupTopLevel(std::string_view name, std::string_view qualifier) const {
    if (!qualifier.empty()) {
        auto nsIt = p_.nsGlobals_.find(qualifier);
        if (nsIt != p_.nsGlobals_.end()) {
            auto it = nsIt->second.find(name);
            if (it != nsIt->second.end()) {
                return it->second;
            }
        }
        return -1;
    }
    if (file_ >= 0) {
        if (auto privFile = p_.filePrivates_.find(file_); privFile != p_.filePrivates_.end()) {
            if (auto it = privFile->second.find(name); it != privFile->second.end()) {
                return it->second;
            }
        }
        if (f_ && !f_->ns.empty()) {
            if (auto nsIt = p_.nsGlobals_.find(f_->ns); nsIt != p_.nsGlobals_.end()) {
                if (auto it = nsIt->second.find(name); it != nsIt->second.end()) {
                    return it->second;
                }
            }
        }
    }
    if (auto it = p_.globals_.find(name); it != p_.globals_.end()) {
        return it->second;
    }
    return -1;
}

int Binder::LookupNamespace(std::string_view name) const {
    auto it = p_.namespaces_.find(name);
    return it == p_.namespaces_.end() ? -1 : it->second;
}

// 지역 → 스크립트 멤버(조상·override 패치 포함) → 같은 파일 private → 같은 네임스페이스 → 전역 → 호스트 → 언어 내장 → 네임스페이스 이름.
// 컴파일러는 이름 종류마다 따로 찾지만 멤버는 전역·호스트·내장 이름과 겹칠 수 없어 맞는 코드에서는 결과가 같다
int Binder::LookupName(std::string_view name) const {
    if (int id = LookupLocal(name); id >= 0) {
        return id;
    }
    if (int id = LookupScriptMember(name); id >= 0) {
        return id;
    }
    if (int id = LookupTopLevel(name); id >= 0) {
        return id;
    }
    if (auto it = p_.hostGlobal_.find(name); it != p_.hostGlobal_.end()) {
        return it->second;
    }
    if (auto it = p_.builtins_.find(name); it != p_.builtins_.end()) {
        return it->second;
    }
    if (int id = LookupNamespace(name); id >= 0) {
        return id;
    }
    return -1;
}

// 컴파일러(IsVisibleNamespace)처럼 지역·인자·필드·상수·상수 배열·enum 만 같은 이름의 네임스페이스를 가린다.
// 함수·스크립트·record·시그널처럼 값이 아닌 이름은 가리지 않아 Ns.이름 이 네임스페이스 접근이 된다
int Binder::LookupReceiver(std::string_view name) const {
    int id = LookupName(name);
    int ns = LookupNamespace(name);
    if (id < 0 || ns < 0 || id == ns) {
        return id;
    }
    switch (p_.symbols_[id].kind) {
        case SymbolKind::Local:
        case SymbolKind::Param:
        case SymbolKind::Field:
        case SymbolKind::Const:
        case SymbolKind::ConstArray:
        case SymbolKind::Enum:
        case SymbolKind::HostEnum: return id;
        default: return ns;
    }
}

int Binder::LookupCallee(std::string_view name) const {
    if (int id = LookupScriptMember(name); id >= 0 && p_.symbols_[id].kind == SymbolKind::Method) {
        return id;
    }
    if (int id = LookupTopLevel(name); id >= 0 && p_.symbols_[id].kind == SymbolKind::Function) {
        return id;
    }
    if (auto it = p_.hostGlobal_.find(name); it != p_.hostGlobal_.end()) {
        return it->second;
    }
    if (auto it = p_.builtins_.find(name); it != p_.builtins_.end()) {
        return it->second;
    }
    return LookupName(name);
}

int Binder::LookupType(std::string_view name, std::string_view qualifier) const {
    if (int id = LookupTopLevel(name, qualifier); id >= 0) {
        SymbolKind kind = p_.symbols_[id].kind;
        if (kind == SymbolKind::Record || kind == SymbolKind::Enum) {
            return id;
        }
    }
    if (qualifier.empty()) {
        if (auto it = p_.hostGlobal_.find(name);
            it != p_.hostGlobal_.end() && p_.symbols_[it->second].kind == SymbolKind::HostEnum) {
            return it->second;
        }
    }
    return -1;
}

int Binder::LookupScript(std::string_view name, std::string_view qualifier) const {
    if (int id = LookupTopLevel(name, qualifier); id >= 0 && p_.symbols_[id].kind == SymbolKind::Script) {
        return id;
    }
    return -1;
}

int Binder::LookupMember(const TypeRef& receiver, std::string_view name) const {
    auto memberOf = [&](int owner) -> int {
        auto members = p_.members_.find(owner);
        if (owner < 0 || members == p_.members_.end()) {
            return -1;
        }
        auto it = members->second.find(name);
        return it == members->second.end() ? -1 : it->second;
    };
    switch (receiver.kind) {
        case TypeKind::NamespaceName: {
            auto nsIt = p_.nsGlobals_.find(receiver.name);
            if (nsIt != p_.nsGlobals_.end()) {
                auto it = nsIt->second.find(name);
                if (it != nsIt->second.end()) {
                    return it->second;
                }
            }
            return -1;
        }
        case TypeKind::EnumName:
        case TypeKind::Record:
            return memberOf(receiver.symbol >= 0 ? receiver.symbol : LookupType(receiver.name, receiver.qualifier));
        case TypeKind::ConstArray: return name == "Length" ? p_.lengthSymbol_ : -1;
        case TypeKind::Vec2:
        case TypeKind::Vec3:
        case TypeKind::Vec4:
        case TypeKind::Quat:
        case TypeKind::Color: {
            auto it = p_.valueMembers_.find(receiver.kind);
            if (it != p_.valueMembers_.end()) {
                for (int id : it->second) {
                    if (p_.symbols_[id].name == name) {
                        return id;
                    }
                }
            }
            return -1;
        }
        case TypeKind::Object: {
            auto it = p_.hostObject_.find(name);
            return it == p_.hostObject_.end() ? -1 : it->second;
        }
        default: return -1;
    }
}

// ---- Binder: 자리 되살리기 -----------------------------------------------------------------------------------------

void Binder::EnterAt(int file, Position pos) {
    file_ = file;
    f_ = p_.files_[file].get();
    record_ = false;
    script_ = state_ = body_ = -1;
    innermost_ = ScopeKind::File;
    localStack_.clear();
    scopeStack_.clear();
    // 범위는 연 순서로 들어 있어서 pos 를 담는 것만 고르면 바깥 → 안쪽 순서가 된다
    for (const Scope& scope : f_->scopes) {
        if (!scope.range.Contains(pos)) {
            continue;
        }
        innermost_ = scope.kind;
        if (scope.kind == ScopeKind::Script) {
            script_ = scope.owner;
        } else if (scope.kind == ScopeKind::State) {
            state_ = scope.owner;
        } else if (scope.kind == ScopeKind::Body) {
            body_ = scope.owner;
        }
        std::vector<int> visible;
        for (int id : scope.locals) {
            if (p_.symbols_[id].pos < pos) {
                visible.push_back(id);
            }
        }
        localStack_.push_back(std::move(visible));
    }
}

TypeRef Binder::TypeOfSource(std::string_view source) {
    std::string code = std::string(source) + ";";
    Parser parser(Lex(code));
    std::vector<StmtPtr> program = parser.Program();
    if (program.size() != 1 || program[0]->kind != StmtKind::Expr || !program[0]->value) {
        return {};
    }
    return BindReceiver(*program[0]->value);
}

// ---- Binder: 토큰 자리 계산 ----------------------------------------------------------------------------------------

int Binder::TokenIndex(const Token& token) const {
    Position target = TokenStart(token);
    auto it = std::lower_bound(f_->tokens.begin(), f_->tokens.end(), target,
                               [](const Token& t, Position p) { return TokenStart(t) < p; });
    if (it == f_->tokens.end() || TokenStart(*it) != target) {
        return -1;
    }
    return static_cast<int>(it - f_->tokens.begin());
}

namespace {

// 짝이 없는 여는 괄호는 파일 끝까지 간다(입력 중인 블록 안에서도 범위가 살아 있게)
Position EndOfMatch(const SourceFile& f, int close) {
    if (close < 0) {
        Position last = TokenStart(f.tokens.back());
        return {last.line + 1, 1};
    }
    return TokenEnd(f.tokens[close]);
}

}  // namespace

Range Binder::BraceRange(const Token& from) const {
    int i = TokenIndex(from);
    if (i < 0) {
        return {TokenStart(from), TokenEnd(from)};
    }
    for (int k = i; k < static_cast<int>(f_->tokens.size()); k++) {
        TokenKind kind = f_->tokens[k].kind;
        if (kind == TokenKind::LeftBrace) {
            return {TokenStart(f_->tokens[k]), EndOfMatch(*f_, f_->match[k])};
        }
        if (kind == TokenKind::Semicolon || kind == TokenKind::RightBrace || kind == TokenKind::Eof) {
            break;
        }
        if ((kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket) && f_->match[k] > k) {
            k = f_->match[k];
        }
    }
    return {TokenStart(from), TokenEnd(from)};
}

Range Binder::ExtentFrom(const Token& from) const {
    int i = TokenIndex(from);
    if (i < 0) {
        return {TokenStart(from), TokenEnd(from)};
    }
    for (int k = i; k < static_cast<int>(f_->tokens.size()); k++) {
        TokenKind kind = f_->tokens[k].kind;
        if (kind == TokenKind::LeftBrace) {
            int close = f_->match[k];
            int end = close;
            if (close >= 0 && close + 1 < static_cast<int>(f_->tokens.size()) &&
                f_->tokens[close + 1].kind == TokenKind::Semicolon) {
                end = close + 1;
            }
            return {TokenStart(from), EndOfMatch(*f_, end)};
        }
        if (kind == TokenKind::Semicolon) {
            return {TokenStart(from), TokenEnd(f_->tokens[k])};
        }
        if (kind == TokenKind::RightBrace || kind == TokenKind::Eof) {
            return {TokenStart(from), k > i ? TokenEnd(f_->tokens[k - 1]) : TokenEnd(from)};
        }
        if ((kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket) && f_->match[k] > k) {
            k = f_->match[k];
        }
    }
    return {TokenStart(from), TokenEnd(from)};
}

Range Binder::ForRange(const Token& forToken) const {
    int i = TokenIndex(forToken);
    if (i < 0 || i + 1 >= static_cast<int>(f_->tokens.size()) || f_->tokens[i + 1].kind != TokenKind::LeftParen ||
        f_->match[i + 1] < 0) {
        return {TokenStart(forToken), EndOfMatch(*f_, -1)};
    }
    int bodyStart = f_->match[i + 1] + 1;
    if (bodyStart >= static_cast<int>(f_->tokens.size())) {
        return {TokenStart(forToken), EndOfMatch(*f_, -1)};
    }
    Range body = ExtentFrom(f_->tokens[bodyStart]);
    return {TokenStart(forToken), body.end};
}

std::string Binder::InitializerText(const Token& name) const {
    int i = TokenIndex(name);
    if (i < 0 || i + 1 >= static_cast<int>(f_->tokens.size()) || f_->tokens[i + 1].kind != TokenKind::Equal) {
        return {};
    }
    int start = i + 2;
    int k = start;
    for (; k < static_cast<int>(f_->tokens.size()); k++) {
        TokenKind kind = f_->tokens[k].kind;
        if (kind == TokenKind::Semicolon || kind == TokenKind::Comma || kind == TokenKind::RightBrace ||
            kind == TokenKind::Eof || kind == TokenKind::Error) {
            break;
        }
        if ((kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket || kind == TokenKind::LeftBrace) &&
            f_->match[k] > k) {
            k = f_->match[k];
        }
    }
    if (k <= start) {
        return {};
    }
    const char* base = f_->text.data();
    const char* textEnd = base + f_->text.size();
    const Token& first = f_->tokens[start];
    const Token& last = f_->tokens[k - 1];
    if (first.kind == TokenKind::Error || last.kind == TokenKind::Error ||
        first.text.data() < base || first.text.data() > textEnd ||
        last.text.data() < base || last.text.data() + last.text.size() > textEnd) {
        return {};
    }
    size_t begin = static_cast<size_t>(first.text.data() - base);
    size_t end = static_cast<size_t>(last.text.data() - base) + last.text.size();
    if (end < begin) {
        return {};
    }
    std::string text = Trim(std::string_view(f_->text).substr(begin, end - begin));
    // 여러 줄 초기값은 한 줄로 접고 길면 자른다
    std::string flat;
    bool space = false;
    for (char c : text) {
        if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
            space = true;
            continue;
        }
        if (space && !flat.empty()) {
            flat += ' ';
        }
        space = false;
        flat += c;
    }
    if (flat.size() > 80) {
        size_t cut = 77;
        while (cut > 0 && (static_cast<unsigned char>(flat[cut]) & 0xC0) == 0x80) {
            cut--;
        }
        flat = flat.substr(0, cut) + "...";
    }
    return flat;
}

// 선언 바로 위에 붙은 // 주석 줄들. 없으면 선언 줄 끝의 // 주석
std::string Binder::LeadingDoc(Position pos) const {
    std::vector<std::string> lines;
    for (int line = pos.line - 1; line >= 1; line--) {
        std::string text = Trim(LineText(*f_, line));
        if (!text.starts_with("//")) {
            break;
        }
        size_t start = text.find_first_not_of('/');
        lines.push_back(start == std::string::npos ? std::string() : Trim(text.substr(start)));
    }
    std::string doc;
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
        if (!doc.empty()) {
            doc += '\n';
        }
        doc += *it;
    }
    if (!doc.empty()) {
        return doc;
    }
    std::string_view line = LineText(*f_, pos.line);
    bool inString = false;
    for (size_t i = 0; i + 1 < line.size(); i++) {
        if (line[i] == '"' && (i == 0 || line[i - 1] != '\\')) {
            inString = !inString;
        } else if (!inString && line[i] == '/' && line[i + 1] == '/') {
            std::string_view rest = line.substr(i);
            size_t start = rest.find_first_not_of('/');
            return start == std::string_view::npos ? std::string() : Trim(rest.substr(start));
        }
    }
    return {};
}

// ---- Project ---------------------------------------------------------------------------------------------------

void Project::Build(std::vector<FileInput> files, const Host& host, int tickRate) {
    host_ = &host;
    tickRate_ = tickRate;
    compiled_.reset();
    files_.clear();
    symbols_.clear();
    globals_.clear();
    nsGlobals_.clear();
    filePrivates_.clear();
    namespaces_.clear();
    overrideTarget_.clear();
    overrides_.clear();
    slotBase_.clear();
    slotGroups_.clear();
    patchedBy_.clear();
    hostGlobal_.clear();
    hostObject_.clear();
    builtins_.clear();
    events_.clear();
    members_.clear();
    states_.clear();
    scriptBase_.clear();
    valueMembers_.clear();
    lengthSymbol_ = -1;

    for (size_t i = 0; i < files.size(); i++) {
        auto f = std::make_unique<SourceFile>();
        f->path = std::move(files[i].path);
        f->text = std::move(files[i].text);
        f->layer = files[i].layer;
        f->tokens = Lex(f->text, static_cast<int>(i));
        Parser parser(f->tokens, f->path);
        f->ast = parser.Program();
        f->lineStarts.push_back(f->text.starts_with("\xEF\xBB\xBF") ? 3 : 0);
        for (size_t k = 0; k < f->text.size(); k++) {
            if (f->text[k] == '\n') {
                f->lineStarts.push_back(k + 1);
            }
        }
        // 괄호 짝: 종류가 맞는 여는 괄호와만 짝짓는다
        f->match.assign(f->tokens.size(), -1);
        std::vector<int> stack;
        for (int k = 0; k < static_cast<int>(f->tokens.size()); k++) {
            TokenKind kind = f->tokens[k].kind;
            if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket || kind == TokenKind::LeftBrace) {
                stack.push_back(k);
            } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket || kind == TokenKind::RightBrace) {
                TokenKind open = kind == TokenKind::RightParen     ? TokenKind::LeftParen
                                 : kind == TokenKind::RightBracket ? TokenKind::LeftBracket
                                                                   : TokenKind::LeftBrace;
                // 짝이 안 맞는 닫는 괄호는 같은 종류의 여는 괄호가 나올 때까지 버린다
                auto it = std::find_if(stack.rbegin(), stack.rend(),
                                       [&](int s) { return f->tokens[s].kind == open; });
                if (it != stack.rend()) {
                    int s = *it;
                    stack.erase(std::next(it).base(), stack.end());
                    f->match[s] = k;
                    f->match[k] = s;
                }
            }
        }
        files_.push_back(std::move(f));
    }

    Binder binder(*this);
    binder.DeclareHost();
    // 상위 레이어 override 가 항상 베이스 선언 뒤에 수집되도록 (레이어 오름차순, 파일 순서)로 선언을 모은다
    std::vector<int> declOrder(FileCount());
    for (int i = 0; i < FileCount(); i++) {
        declOrder[i] = i;
    }
    std::stable_sort(declOrder.begin(), declOrder.end(),
                     [&](int a, int b) { return files_[a]->layer < files_[b]->layer; });
    for (int i : declOrder) {
        binder.DeclareFile(i);
    }
    binder.ResolveTypes();
    binder.LinkOverrides();
    for (int i = 0; i < FileCount(); i++) {
        binder.BindFile(i);
    }
}

int Project::FindFile(std::string_view path) const {
    for (int i = 0; i < FileCount(); i++) {
        if (files_[i]->path == path) {
            return i;
        }
    }
    return -1;
}

int Project::SymbolAt(int file, Position pos, Range* range) const {
    if (file < 0 || file >= FileCount()) {
        return -1;
    }
    const std::vector<Occurrence>& occ = files_[file]->occurrences;
    auto it = std::upper_bound(occ.begin(), occ.end(), pos,
                               [](Position p, const Occurrence& o) { return p < o.pos; });
    // 커서가 이름 바로 뒤에 있어도 그 이름으로 친다
    while (it != occ.begin()) {
        --it;
        if (it->pos.line != pos.line || it->pos.column + it->length < pos.column) {
            break;
        }
        if (range) {
            *range = {it->pos, {it->pos.line, it->pos.column + it->length}};
        }
        return it->symbol;
    }
    return -1;
}

std::vector<SymbolLocation> Project::References(int symbol, bool includeDeclaration) const {
    std::vector<SymbolLocation> out;
    if (symbol < 0) {
        return out;
    }
    // 쓰인 자리는 묶음의 어느 선언(맨 바깥은 뿌리, 스크립트 멤버는 가장 가까운 선언)에든 묶여 있으므로 묶음 전체로 찾는다
    const std::vector<int> group = NameGroup(symbol);
    for (int f = 0; f < FileCount(); f++) {
        for (const Occurrence& o : files_[f]->occurrences) {
            if (std::find(group.begin(), group.end(), o.symbol) != group.end() &&
                (includeDeclaration || !o.declaration)) {
                out.push_back({f, o.pos, o.length, o.declaration});
            }
        }
    }
    return out;
}

std::vector<int> Project::NameGroup(int symbol) const {
    if (symbol < 0) {
        return {};
    }
    int root = symbol;
    if (auto it = overrideTarget_.find(root); it != overrideTarget_.end()) {
        root = it->second;
    }
    for (auto it = slotBase_.find(root); it != slotBase_.end(); it = slotBase_.find(root)) {
        root = it->second;
    }
    std::vector<int> group{root};
    if (auto it = overrides_.find(root); it != overrides_.end()) {
        group.insert(group.end(), it->second.begin(), it->second.end());
    }
    if (auto it = slotGroups_.find(root); it != slotGroups_.end()) {
        group.insert(group.end(), it->second.begin(), it->second.end());
    }
    return group;
}

// 맨 바깥 override 와 override script 패치의 멤버는 덮어쓰는 선언으로 간다. 쓰인 자리는 모두 그쪽에 묶이므로 그곳이 그 이름의
// 선언이다. 자손 스크립트의 멤버는 그 자손에서 쓰인 자리가 실제로 부르는 선언이라 조상으로 올라가지 않는다
int Project::DefinitionOf(int symbol) const {
    if (auto it = overrideTarget_.find(symbol); it != overrideTarget_.end()) {
        return it->second;
    }
    auto inPatch = [&](int member) {
        const int owner = symbols_[member].parent;
        return owner >= 0 && symbols_[owner].kind == SymbolKind::Script && symbols_[owner].isOverride;
    };
    while (symbol >= 0 && inPatch(symbol)) {
        auto it = slotBase_.find(symbol);
        if (it == slotBase_.end()) {
            break;
        }
        symbol = it->second;
    }
    return symbol;
}

int Project::EffectiveOf(int symbol) const {
    if (symbol < 0) {
        return symbol;
    }
    int root = symbol;
    if (auto it = overrideTarget_.find(root); it != overrideTarget_.end()) {
        root = it->second;
    }
    if (symbols_[root].kind != SymbolKind::Script) {
        if (auto it = overrides_.find(root); it != overrides_.end() && !it->second.empty()) {
            return it->second.back();
        }
    }
    for (auto it = patchedBy_.find(symbol); it != patchedBy_.end(); it = patchedBy_.find(symbol)) {
        symbol = it->second;
    }
    return symbol;
}

bool Project::CanRename(int symbol) const {
    if (symbol < 0) {
        return false;
    }
    const Symbol& s = symbols_[symbol];
    return s.file >= 0 && s.kind != SymbolKind::Handler;
}

std::vector<int> Project::FindSymbols(std::string_view query) const {
    std::vector<int> out;
    for (int i = 0; i < SymbolCount(); i++) {
        const Symbol& s = symbols_[i];
        if (s.file < 0 || s.kind == SymbolKind::Local || s.kind == SymbolKind::Param || s.kind == SymbolKind::Handler) {
            continue;
        }
        if (ContainsIgnoreCase(s.name, query)) {
            out.push_back(i);
        }
    }
    return out;
}

std::vector<Diagnostic> Project::Compile() const { return CompiledResult().result.diagnostics; }

const Project::Compiled& Project::CompiledResult() const {
    if (compiled_) {
        return *compiled_;
    }
    compiled_ = std::make_unique<Compiled>();
    std::vector<SourceUnit> units;
    units.reserve(files_.size());
    for (const auto& f : files_) {
        units.push_back({f->path, f->text, f->layer});
    }
    if (!units.empty() && host_) {
        CompileOptions options;
        options.tickRate = tickRate_;
        options.exportPrivateConstants = true;  // hover 가 private 상수의 값도 보인다
        compiled_->result = CompileUnits(units, compiled_->strings, *host_, options);
    }
    return *compiled_;
}

Position Project::PositionOf(int file, size_t offset) const {
    const SourceFile& f = *files_[file];
    offset = std::clamp(offset, f.lineStarts[0], f.text.size());
    auto it = std::upper_bound(f.lineStarts.begin(), f.lineStarts.end(), offset);
    int line = static_cast<int>(it - f.lineStarts.begin());
    size_t start = f.lineStarts[line - 1];
    return {line, 1 + CodepointLength(std::string_view(f.text).substr(start, offset - start))};
}

size_t Project::OffsetOf(int file, Position pos) const {
    const SourceFile& f = *files_[file];
    if (pos.line < 1) {
        return 0;
    }
    if (pos.line > static_cast<int>(f.lineStarts.size())) {
        return f.text.size();
    }
    std::string_view line = LineText(f, pos.line);
    size_t offset = f.lineStarts[pos.line - 1];
    int column = 1;
    size_t k = 0;
    while (k < line.size() && column < pos.column) {
        k++;
        while (k < line.size() && (static_cast<unsigned char>(line[k]) & 0xC0) == 0x80) {
            k++;
        }
        column++;
    }
    return offset + k;
}

}  // namespace loom::lsp
