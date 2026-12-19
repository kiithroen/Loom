// 함수 효과 추론(멈출 수 있는가·go 할 수 있는가)과 스크립트 상속 펼치기·수집, 스크립트·상태 핸들러 방출을 맡는다
#include "Loom/CompilerDetail.h"

#include <algorithm>
#include <format>
#include <optional>
#include <span>
#include <utility>

namespace loom::detail {

// "Deep → Sleep → wait" 처럼 멈추는(wait 가 거짓이면 go 하는) 까닭까지 가는 길. 부른 함수를 따라가 직접 까닭에서 끝난다
std::string EffectPath(const FunctionInfo& fn, bool wait) {
    std::string path = DisplaySymbolName(fn.name);
    const FunctionInfo* current = &fn;
    while (const FunctionInfo* via = wait ? current->waitVia : current->goVia) {
        path += " → ";
        path += DisplaySymbolName(via->name);
        current = via;
    }
    path += " → ";
    path += wait ? current->waitCause : "go";
    return path;
}

namespace {

// 함수 안에서 이름 name 이 지역 변수·인자·스크립트 멤버·상수·enum 에 가려지지 않은 네임스페이스인가
bool IsVisibleNamespaceInEffects(const ModuleContext& context, const FunctionInfo& fn,
                                 const std::vector<std::string_view>& shadowed, std::string_view name) {
    if (!context.HasNamespace(name)) {
        return false;
    }
    if (std::find(shadowed.begin(), shadowed.end(), name) != shadowed.end()) {
        return false;
    }
    if (fn.script >= 0 && fn.script < static_cast<int>(context.scripts.size())) {
        const ScriptContext& sc = context.scripts[fn.script];
        if (VisibleMemberIndex(sc, sc.fields, fn.owner, name, [](const FieldContext& f) { return f.name; }) >= 0 ||
            VisibleMemberIndex(sc, sc.constants, fn.owner, name, [](const ConstInfo& c) { return c.name; }) >= 0 ||
            VisibleMemberIndex(sc, sc.arrays, fn.owner, name, [](const ConstArrayInfo& a) { return a.name; }) >= 0) {
            return false;
        }
    }
    if (context.FindGlobalConst(name, fn.declFile) || context.FindGlobalConstArray(name, fn.declFile) ||
        context.FindEnum(name, fn.declFile)) {
        return false;
    }
    return true;
}

// 함수 본문을 훑어 직접 효과(wait, go, 멈추는 호스트 함수)와 부르는 스크립트 함수를 모은다
void CollectEffects(const ModuleContext& context, FunctionInfo& fn, const Expr* e,
                    const std::vector<std::string_view>& shadowed) {
    if (!e) {
        return;
    }
    if (e->kind == ExprKind::Wait && !fn.mayWait) {
        fn.mayWait = true;
        fn.waitCause = "wait";
    }
    if (e->kind == ExprKind::Call && e->left->kind == ExprKind::Name) {
        std::string_view name = e->left->token.text;
        const ScriptContext* script = fn.script >= 0 && fn.script < static_cast<int>(context.scripts.size())
                                          ? &context.scripts[static_cast<size_t>(fn.script)]
                                          : nullptr;
        if (const FunctionInfo* callee = LookupFunction(context, name, script, fn.declFile, {}, fn.owner)) {
            fn.callees.push_back(callee);
        } else if (const HostFunction* host = context.host.Find(name); host && host->waits && !fn.mayWait) {
            fn.mayWait = true;
            fn.waitCause = host->name;
        }
    } else if (e->kind == ExprKind::Call && e->left->kind == ExprKind::Member) {
        if (e->left->left->kind == ExprKind::Name &&
            IsVisibleNamespaceInEffects(context, fn, shadowed, e->left->left->token.text)) {
            if (const FunctionInfo* callee =
                    LookupFunction(context, e->left->token.text, nullptr, fn.declFile, e->left->left->token.text)) {
                fn.callees.push_back(callee);
            }
        } else if (const HostFunction* host = context.host.FindObjectMember(e->left->token.text);
                   host && host->waits && !fn.mayWait) {
            fn.mayWait = true;
            fn.waitCause = host->name;
        }
    }
    CollectEffects(context, fn, e->left.get(), shadowed);
    CollectEffects(context, fn, e->right.get(), shadowed);
    CollectEffects(context, fn, e->third.get(), shadowed);
    for (const ExprPtr& arg : e->args) {
        CollectEffects(context, fn, arg.get(), shadowed);
    }
}

void CollectEffects(const ModuleContext& context, FunctionInfo& fn, const Stmt* s,
                    std::vector<std::string_view>& shadowed) {
    if (!s) {
        return;
    }
    if (s->kind == StmtKind::Wait && !fn.mayWait) {
        fn.mayWait = true;
        fn.waitCause = "wait";
    }
    if (s->kind == StmtKind::Go) {
        fn.mayGo = true;
    }
    // 컴파일러가 스코프를 여는 자리와 같아야 한다(블록, for, switch 와 그 case 섹션마다)
    const bool scoped = s->kind == StmtKind::Block || s->kind == StmtKind::For || s->kind == StmtKind::Switch ||
                        s->kind == StmtKind::Case;
    const size_t mark = shadowed.size();
    CollectEffects(context, fn, s->init.get(), shadowed);
    CollectEffects(context, fn, s->target.get(), shadowed);
    CollectEffects(context, fn, s->value.get(), shadowed);
    for (const ExprPtr& item : s->cases) {
        CollectEffects(context, fn, item.get(), shadowed);
    }
    if (s->kind == StmtKind::Var || s->kind == StmtKind::Const || s->kind == StmtKind::ConstArray) {
        shadowed.push_back(s->name.text);
    }
    for (const StmtPtr& child : s->body) {
        CollectEffects(context, fn, child.get(), shadowed);
    }
    // if·while·for·watch 의 몸통은 블록이 아니어도 컴파일러가 제 스코프를 연다(ScopedStatement). defer·트랙 본문은 따로 컴파일한다
    for (const Stmt* child : {s->branch.get(), s->elseBranch.get()}) {
        const size_t childMark = shadowed.size();
        CollectEffects(context, fn, child, shadowed);
        shadowed.resize(childMark);
    }
    CollectEffects(context, fn, s->step.get(), shadowed);
    if (scoped) {
        shadowed.resize(mark);
    }
}

}  // namespace

// 함수마다 멈출 수 있는지·go 할 수 있는지 정한다. 직접 효과를 모은 뒤, 그런 함수를 부르는 함수로 더 바뀌지 않을 때까지 퍼뜨린다(고정점).
// 재귀가 있어도 끝난다: 성질은 거짓에서 참으로만 바뀌고 함수 수가 유한하다. 함수 순서대로 돌므로 결과와 까닭의 길이 결정적이다
void InferEffects(ModuleContext& context) {
    for (FunctionInfo& fn : context.functions) {
        std::vector<std::string_view> shadowed;
        shadowed.reserve(fn.decl->params.size());
        for (const Param& param : fn.decl->params) {
            shadowed.push_back(param.name.text);
        }
        CollectEffects(context, fn, fn.decl->branch.get(), shadowed);
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (FunctionInfo& fn : context.functions) {
            for (const FunctionInfo* callee : fn.callees) {
                if (callee->mayWait && !fn.mayWait) {
                    fn.mayWait = true;
                    fn.waitVia = callee;
                    changed = true;
                }
                if (callee->mayGo && !fn.mayGo) {
                    fn.mayGo = true;
                    fn.goVia = callee;
                    changed = true;
                }
            }
        }
    }
}

// 상속을 펼친 스크립트의 멤버. 조상부터 차례로 겹쳐 쌓는다
struct MergedScript {
    std::vector<const Stmt*> members;
    std::vector<char> initial;  // members 와 짝. initial 상태인가
};

// member 가 앞서 쌓인 inherited 의 자리를 차지하는가. 필드·함수·상태는 이름, 스크립트 바로 아래의 핸들러는 종류(와 on 의 이벤트 이름)로 본다.
// 스크립트 상수·상수 배열·시그널은 자리가 아니라 조상의 공용 것과 이름이 겹치면 오류다. private 멤버는 자리를 내주지 않는다(바뀌지 않는다)
static bool SameSlot(const Stmt& inherited, const Stmt& member) {
    if (inherited.kind != member.kind || inherited.isPrivate) {
        return false;
    }
    switch (inherited.kind) {
        case StmtKind::Var:
        case StmtKind::Function:
        case StmtKind::State: return inherited.name.text == member.name.text;
        case StmtKind::Handler:
            return inherited.token.kind == member.token.kind &&
                   (inherited.token.kind != TokenKind::KwOn || inherited.name.text == member.name.text);
        default: return false;
    }
}

// 진단 부작용 없이 멤버 타입 토큰을 실제 Type 으로 푼다. 선언되지 않은 사용자 타입이면 nullopt
static std::optional<Type> ResolveMemberType(const ModuleContext& context, const Token& tok, bool isArray,
                                             const Token& qual, int file, bool allowVoid) {
    if (tok.kind == TokenKind::KwVoid) {
        if (allowVoid && !isArray) {
            return Type{StaticType::Nil};
        }
        return std::nullopt;
    }
    Type base;
    if (tok.kind == TokenKind::Identifier) {
        if (!qual.text.empty() && !context.HasNamespace(qual.text)) {
            return std::nullopt;
        }
        if (int recIdx = context.FindRecordIndex(tok.text, file, qual.text); recIdx >= 0) {
            base = {StaticType::Record, recIdx};
        } else if (int enumIdx = context.FindEnumIndex(tok.text, file, qual.text); enumIdx >= 0) {
            base = {StaticType::Enum, enumIdx};
        } else {
            return std::nullopt;
        }
    } else {
        base = DeclaredType(tok.kind);
    }
    return isArray ? ArrayOf(base) : base;
}

// 해석된 타입이 같은가. 네임스페이스 안(Stat)과 바깥(ModA.Stat)의 같은 타입은 같고, 다른 스코프의 동명 타입은 다르다
static bool SameResolvedType(const ModuleContext& context, const Token& a, bool aArray, const Token& aQual, int aFile,
                             const Token& b, bool bArray, const Token& bQual, int bFile, bool allowVoid = false) {
    std::optional<Type> ta = ResolveMemberType(context, a, aArray, aQual, aFile, allowVoid);
    std::optional<Type> tb = ResolveMemberType(context, b, bArray, bQual, bFile, allowVoid);
    if (ta && tb) {
        return *ta == *tb;
    }
    if (a.kind != b.kind || aArray != bArray || aQual.text != bQual.text) {
        return false;
    }
    return a.kind != TokenKind::Identifier || a.text == b.text;
}

// 이름 공간 하나를 함께 쓰는 스크립트 멤버(필드·함수·상수·상수 배열·시그널). private 를 붙일 수 있는 멤버다
static bool IsNamedMember(const Stmt& member) {
    switch (member.kind) {
        case StmtKind::Var:
        case StmtKind::Function:
        case StmtKind::Const:
        case StmtKind::ConstArray:
        case StmtKind::Signal: return true;
        default: return false;
    }
}

// 진단에 쓰는 멤버 종류 이름. 조사를 붙여 쓰는 자리마다 꼴이 달라 함께 둔다
struct MemberKindWords {
    std::string_view plain;    // "필드"
    std::string_view object;   // "필드를"
    std::string_view subject;  // "필드가"
    std::string_view with;     // "필드와"
};

static MemberKindWords MemberKindOf(const Stmt& member) {
    switch (member.kind) {
        case StmtKind::Var: return {"필드", "필드를", "필드가", "필드와"};
        case StmtKind::Function: return {"함수", "함수를", "함수가", "함수와"};
        case StmtKind::Const:
        case StmtKind::ConstArray: return {"상수", "상수를", "상수가", "상수와"};
        case StmtKind::Signal: return {"시그널", "시그널을", "시그널이", "시그널과"};
        case StmtKind::State: return {"상태", "상태를", "상태가", "상태와"};
        default: return {"핸들러", "핸들러를", "핸들러가", "핸들러와"};
    }
}

// 진단에 보이는 자리의 이름. 핸들러는 "on Hit"·"update", 나머지는 선언한 이름이다
static std::string SlotLabel(const Stmt& member) {
    if (member.kind != StmtKind::Handler) {
        return std::string(member.name.text);
    }
    return member.token.kind == TokenKind::KwOn ? std::format("on {}", member.name.text)
                                                : std::string(member.token.text);
}

// 진단을 붙일 자리. 핸들러는 이름이 없을 수 있어(update) 키워드를 가리킨다
static const Token& SlotToken(const Stmt& member) {
    return member.kind == StmtKind::Handler ? member.token : member.name;
}

// 두 이름의 편집 거리(글자를 넣고 빼고 바꾸는 횟수). 대소문자만 다른 글자는 같은 글자로 본다. 이름은 ASCII 라 바이트로 센다
static size_t NameEditDistance(std::string_view a, std::string_view b) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++) {
        row[j] = j;
    }
    for (size_t i = 1; i <= a.size(); i++) {
        size_t diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); j++) {
            const size_t above = row[j];
            const size_t replace = diagonal + (lower(a[i - 1]) == lower(b[j - 1]) ? 0 : 1);
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, replace});
            diagonal = above;
        }
    }
    return row[b.size()];
}

static bool SameSignature(const ModuleContext& context, const Stmt& a, const Stmt& b) {
    if (!SameResolvedType(context, a.token, a.arrayType, a.typeQualifier, a.name.file, b.token, b.arrayType,
                          b.typeQualifier, b.name.file, true) ||
        a.params.size() != b.params.size()) {
        return false;
    }
    for (size_t i = 0; i < a.params.size(); i++) {
        if (!SameResolvedType(context, a.params[i].type, a.params[i].array, a.params[i].typeQualifier, a.name.file,
                              b.params[i].type, b.params[i].array, b.params[i].typeQualifier, b.name.file, false)) {
            return false;
        }
    }
    return true;
}

// 상속 사슬을 뿌리부터 펼친다. 조상마다 한 층으로 겹쳐 쌓는다.
// 앞 층의 자리(공용 필드·공용 함수·상태·스크립트 바로 아래 핸들러)를 바꾸는 선언은 override 를 적어야 하고, override 를 적었으면
// 바꿀 자리가 있어야 한다. 필드는 타입이, 함수는 인자·반환 타입이 같아야 한다. 어느 층이 initial 상태를 적으면 그 층의 것이 처음 상태다.
// 같은 층 안에서 겹친 것은 바꾸지 않고 그대로 두어 CollectScript 가 중복 오류를 낸다.
// private 멤버는 바뀌지 않고 따로 쌓인다. 조상의 공용 멤버와 같은 이름의 새 멤버는 조용히 가리지 않게 오류다
static std::optional<MergedScript> MergeScript(ModuleContext& context, const ScriptEntry& entry,
                                               std::span<const ScriptEntry> scripts) {
    auto findBaseEntry = [&](const ScriptEntry& cur) -> const ScriptEntry* {
        const Token& baseName = cur.decl->base;
        const Token& baseQual = cur.decl->baseQualifier;
        if (!baseQual.text.empty()) {
            for (const ScriptEntry& s : scripts) {
                if (!s.isPrivate && s.ns == baseQual.text && s.shortName == baseName.text) {
                    return &s;
                }
            }
            return nullptr;
        }
        for (const ScriptEntry& s : scripts) {
            if (s.isPrivate && s.declFile == cur.declFile && s.shortName == baseName.text) {
                return &s;
            }
        }
        if (!cur.ns.empty()) {
            for (const ScriptEntry& s : scripts) {
                if (!s.isPrivate && s.ns == cur.ns && s.shortName == baseName.text) {
                    return &s;
                }
            }
        }
        for (const ScriptEntry& s : scripts) {
            if (!s.isPrivate && s.ns.empty() && s.shortName == baseName.text) {
                return &s;
            }
        }
        return nullptr;
    };

    std::vector<const ScriptEntry*> chain{&entry};
    while (!chain.back()->decl->base.text.empty()) {
        const Token& baseName = chain.back()->decl->base;
        const ScriptEntry* base = findBaseEntry(*chain.back());
        if (!base) {
            context.AddError(baseName, std::format("없는 스크립트다: {}", baseName.text));
            return std::nullopt;
        }
        if (std::find(chain.begin(), chain.end(), base) != chain.end()) {
            std::string path;
            for (const ScriptEntry* s : chain) {
                path += std::format("{} → ", s->shortName);
            }
            context.AddError(entry.decl->base, std::format("상속이 돈다: {}{}", path, base->shortName));
            return std::nullopt;
        }
        chain.push_back(base);
    }
    std::reverse(chain.begin(), chain.end());

    MergedScript merged;
    std::vector<size_t> layerOf;
    for (size_t layer = 0; layer < chain.size(); layer++) {
        const Stmt* layerDecl = chain[layer]->decl;
        bool declaresInitial = false;
        for (const StmtPtr& member : layerDecl->body) {
            declaresInitial |= member->kind == StmtKind::State && member->token.kind == TokenKind::KwInitial;
        }
        if (declaresInitial) {
            std::fill(merged.initial.begin(), merged.initial.end(), char{0});
        }
        const size_t inheritedCount = merged.members.size();  // 이 앞까지가 조상에서 온 자리다(이 층이 바꿨어도)
        for (const StmtPtr& member : layerDecl->body) {
            char initial = member->kind == StmtKind::State && member->token.kind == TokenKind::KwInitial ? 1 : 0;
            const bool named = IsNamedMember(*member);
            const MemberKindWords kind = MemberKindOf(*member);
            auto addNew = [&] {
                merged.members.push_back(member.get());
                merged.initial.push_back(initial);
                layerOf.push_back(layer);
            };
            // 앞 층에서 온 같은 자리(바꿀 대상). 같은 층의 것이 이미 그 자리에 있으면 중복이라 CollectScript 에 맡긴다
            const size_t none = merged.members.size();
            size_t slot = none;
            bool duplicate = false;
            for (size_t i = 0; i < merged.members.size() && slot == none; i++) {
                if (SameSlot(*merged.members[i], *member)) {
                    if (layerOf[i] < layer) {
                        slot = i;
                    } else {
                        duplicate = true;
                    }
                }
            }
            if (duplicate && slot == none) {
                addNew();
                continue;
            }
            // 앞 층의 공용 멤버 가운데 이름이 같은 것(종류와 상관없이). 필드·함수·상수·시그널은 이름 공간 하나를 쓴다
            size_t sameName = none;
            for (size_t i = 0; named && i < merged.members.size() && sameName == none; i++) {
                const Stmt& inherited = *merged.members[i];
                if (layerOf[i] < layer && !inherited.isPrivate && IsNamedMember(inherited) &&
                    inherited.name.text == member->name.text) {
                    sameName = i;
                }
            }
            if (member->isOverride && slot == none) {
                const Token& at = SlotToken(*member);
                if (chain.size() == 1) {
                    context.AddError(at, std::format("조상이 없는 스크립트에서는 override 를 쓸 수 없다: {}", SlotLabel(*member)));
                } else {
                    // 까닭을 짐작할 수 있으면 덧붙인다: 종류가 다른 공용 멤버, private 멤버, 이름이 비슷한 자리
                    std::string hint;
                    if (sameName != none) {
                        hint = std::format(" (조상 {} 에 같은 이름의 공용 {} 있다)", chain[layerOf[sameName]]->owner,
                                           MemberKindOf(*merged.members[sameName]).subject);
                    }
                    for (size_t i = 0; named && hint.empty() && i < merged.members.size(); i++) {
                        const Stmt& inherited = *merged.members[i];
                        if (layerOf[i] < layer && inherited.isPrivate && IsNamedMember(inherited) &&
                            inherited.name.text == member->name.text) {
                            hint = std::format(" (조상 {} 에 같은 이름의 private 멤버가 있다. public 이어야 바꿀 수 있다)",
                                               chain[layerOf[i]]->owner);
                        }
                    }
                    if (hint.empty() && !member->name.text.empty()) {
                        const std::string_view name = member->name.text;
                        size_t best = name.size() / 3 + 1;  // 이보다 멀면 다른 이름으로 본다
                        std::string_view similar;
                        for (size_t i = 0; i < merged.members.size(); i++) {
                            const Stmt& inherited = *merged.members[i];
                            // 핸들러는 on 끼리만 견준다(update 는 이름이 없다)
                            const bool otherHandler =
                                member->kind == StmtKind::Handler && inherited.token.kind != member->token.kind;
                            if (i >= inheritedCount || inherited.kind != member->kind || inherited.isPrivate || otherHandler) {
                                continue;
                            }
                            const size_t distance = NameEditDistance(name, inherited.name.text);
                            if (distance < best) {
                                best = distance;
                                similar = inherited.name.text;
                            }
                        }
                        if (!similar.empty()) {
                            hint = std::format(" (비슷한 이름: {}{})", member->kind == StmtKind::Handler ? "on " : "", similar);
                        }
                    }
                    context.AddError(at, std::format("override 로 바꿀 조상의 {} 없다: {}{}", kind.subject, SlotLabel(*member), hint));
                }
                // 이름이 조상의 공용 멤버와 겹치면 버린다(중복 오류가 따라 나오지 않게). 아니면 새 멤버로 두어 본문이 그 이름을 찾게 한다
                if (sameName == none) {
                    addNew();
                }
                continue;
            }
            if (!member->isOverride && named) {
                // 조상의 공용 멤버와 같은 이름을 다시 선언했다. 조상의 것을 그대로 두고 이 선언은 버린다
                if (slot != none) {
                    context.AddError(member->name, std::format("조상 {} 의 {} 바꾸려면 override 를 붙인다: {}",
                                                               chain[layerOf[slot]]->owner, kind.object, member->name.text));
                    continue;
                }
                if (sameName != none) {
                    context.AddError(member->name,
                                     std::format("조상 {} 의 공용 {} 이름이 같다: {}", chain[layerOf[sameName]]->owner,
                                                 MemberKindOf(*merged.members[sameName]).with, member->name.text));
                    continue;
                }
            }
            if (slot == none) {
                addNew();
                continue;
            }
            if (!member->isOverride) {
                // 상태·핸들러를 override 없이 다시 선언했다. 알리고, 바꾼 것으로 쳐서 initial·go 가 뒤따라 틀어지지 않게 한다
                context.AddError(SlotToken(*member), std::format("조상 {} 의 {} 바꾸려면 override 를 붙인다: {}",
                                                                chain[layerOf[slot]]->owner, kind.object, SlotLabel(*member)));
            }
            const Stmt& inherited = *merged.members[slot];
            if (member->kind == StmtKind::Var &&
                !SameResolvedType(context, inherited.token, inherited.arrayType, inherited.typeQualifier,
                                  inherited.name.file, member->token, member->arrayType, member->typeQualifier,
                                  member->name.file)) {
                context.AddError(member->name, std::format("필드 {} 의 타입이 상속한 것과 다르다", member->name.text));
                continue;
            }
            if (member->kind == StmtKind::Function && !SameSignature(context, inherited, *member)) {
                context.AddError(member->name,
                                 std::format("함수 {} 의 인자·반환 타입이 상속한 것과 다르다", member->name.text));
                continue;
            }
            merged.members[slot] = member.get();
            layerOf[slot] = layer;
            if (declaresInitial) {
                merged.initial[slot] = initial;
            }
        }
    }
    return merged;
}

// 스크립트 하나의 이름·필드·상태를 모은다. 이름이 겹치면 오류다
void CollectScript(ModuleContext& context, const ScriptEntry& entry, std::span<const ScriptEntry> scripts) {
    const Stmt& decl = *entry.decl;
    auto collides = [&](bool isPrivate, std::string_view ns, int file, std::string_view shortName,
                        bool otherPrivate, std::string_view otherNs, int otherFile,
                        std::string_view otherShort) -> bool {
        if (shortName != otherShort) {
            return false;
        }
        if (isPrivate || otherPrivate) {
            return otherFile == file;
        }
        return ns == otherNs;
    };
    auto takenTop = [&](std::string_view name, int& outPrevFile, int& outPrevLine) -> bool {
        outPrevFile = -1;
        outPrevLine = 0;
        if (IsBuiltinName(name) || context.host.Find(name) != nullptr ||
            (!entry.isPrivate && entry.ns.empty() && context.HasNamespace(name))) {
            return true;
        }
        for (const FunctionInfo& fn : context.functions) {
            if (fn.script >= 0) continue;
            const std::string_view oShort = fn.shortName.empty() ? fn.name : fn.shortName;
            if (collides(entry.isPrivate, entry.ns, entry.declFile, name, fn.isPrivate, fn.ns, fn.declFile, oShort)) {
                outPrevFile = fn.declFile;
                outPrevLine = fn.declLine;
                return true;
            }
        }
        for (const ConstInfo& c : context.constants) {
            const std::string_view oShort = c.shortName.empty() ? c.name : c.shortName;
            if (collides(entry.isPrivate, entry.ns, entry.declFile, name, c.isPrivate, c.ns, c.declFile, oShort)) {
                outPrevFile = c.declFile;
                outPrevLine = c.declLine;
                return true;
            }
        }
        for (const ConstArrayInfo& a : context.arrays) {
            const std::string_view oShort = a.shortName.empty() ? a.name : a.shortName;
            if (collides(entry.isPrivate, entry.ns, entry.declFile, name, a.isPrivate, a.ns, a.declFile, oShort)) {
                outPrevFile = a.declFile;
                outPrevLine = a.declLine;
                return true;
            }
        }
        for (const RecordInfo& r : context.records) {
            const std::string_view oShort = r.shortName.empty() ? r.name : r.shortName;
            if (collides(entry.isPrivate, entry.ns, entry.declFile, name, r.isPrivate, r.ns, r.declFile, oShort)) {
                outPrevFile = r.declFile;
                outPrevLine = r.declLine;
                return true;
            }
        }
        return false;
    };
    auto takenMember = [&](std::string_view name, int memberFile) -> bool {
        if (IsBuiltinName(name) || context.host.Find(name) != nullptr) {
            return true;
        }
        if (LookupFunction(context, name, nullptr, memberFile) != nullptr) {
            return true;
        }
        if (context.FindGlobalConst(name, memberFile) != nullptr ||
            context.FindGlobalConstArray(name, memberFile) != nullptr ||
            context.FindRecordIndex(name, memberFile) >= 0) {
            return true;
        }
        return false;
    };
    auto error = [&](const Token& at, std::string message) {
        context.AddError(at, std::move(message));
    };
    for (const ScriptContext& other : context.scripts) {
        const std::string_view oShort = other.shortName.empty() ? other.name : other.shortName;
        if (collides(entry.isPrivate, entry.ns, entry.declFile, entry.shortName, other.isPrivate, other.ns,
                     other.declFile, oShort)) {
            error(decl.name, context.FormatDuplicateMessage(decl.name.text, decl.name, other.declFile, other.declLine));
            return;
        }
    }
    int prevFile = -1;
    int prevLine = 0;
    if (takenTop(decl.name.text, prevFile, prevLine)) {
        error(decl.name, context.FormatDuplicateMessage(decl.name.text, decl.name, prevFile, prevLine));
        return;
    }
    std::optional<MergedScript> merged = MergeScript(context, entry, scripts);
    if (!merged) {
        return;
    }
    const std::string_view fullName = context.MakeSymbolName(entry.ns, entry.shortName, entry.isPrivate, entry.declFile);
    ScriptContext script{fullName, static_cast<int>(context.scripts.size()), &decl, {}, {}, {}, {}, {}, {}, {},
                         entry.shortName, entry.ns, entry.declFile, entry.declLine, entry.isPrivate};
    // private 멤버는 모으기 전에 모두 적는다. 상수 초기값처럼 모으는 도중에 이름을 찾아도 다른 종류의 private 멤버가 공용 멤버를 가린다
    for (const Stmt* member : merged->members) {
        if (member->isPrivate && IsNamedMember(*member)) {
            script.privateMembers.emplace_back(context.MemberOwner(member), member->name.text);
        }
    }
    // 필드·함수·상수·시그널은 이름 공간 하나를 쓴다. 맨 바깥 함수·호스트 함수와도 겹칠 수 없다(가리기 금지).
    // 모듈 안 이름(private 는 내부 이름)이 같거나, 같은 스크립트가 선언한 멤버끼리 이름이 같으면(private 여부와 상관없이) 겹친다
    struct DeclaredMember {
        std::string_view symbol;
        std::string_view owner;
        std::string_view name;
    };
    std::vector<DeclaredMember> names;
    auto duplicateName = [&](const Stmt& member, std::string_view symbol) {
        const std::string_view owner = context.MemberOwner(&member);
        bool duplicate = takenMember(member.name.text, member.name.file);
        for (const DeclaredMember& d : names) {
            duplicate |= d.symbol == symbol || (d.owner == owner && d.name == member.name.text);
        }
        names.push_back({symbol, owner, member.name.text});
        return duplicate;
    };
    for (size_t m = 0; m < merged->members.size(); m++) {
        const Stmt* member = merged->members[m];
        const Token& name = member->name;
        const std::string_view symbol = IsNamedMember(*member) ? context.MemberSymbolName(*member) : name.text;
        const std::string_view owner = context.MemberOwner(member);
        if (member->kind == StmtKind::Function) {
            if (duplicateName(*member, symbol)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
                continue;
            }
            Compiler tc(context, nullptr);
            tc.SetCurrentFile(name.file);
            std::vector<Type> params;
            for (const Param& param : member->params) {
                tc.ClearFailed();
                params.push_back(tc.ResolveType(param.type, false, param.array, param.typeQualifier));
            }
            tc.ClearFailed();
            Type retType = tc.ResolveType(member->token, true, member->arrayType, member->typeQualifier);
            FunctionInfo info{symbol, static_cast<int>(context.functions.size()) + 1, std::move(params),
                              retType, member->token.kind == TokenKind::KwVoid && !member->arrayType,
                              member, script.index, name.text, {}, name.file, name.line, member->isPrivate};
            info.owner = owner;
            context.functions.push_back(std::move(info));
        } else if (member->kind == StmtKind::Var) {
            if (duplicateName(*member, symbol)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else if (member->token.kind == TokenKind::KwVar) {
                error(member->token, "필드에는 var 를 쓸 수 없다. 타입을 적는다");
            } else if (script.fields.size() >= kMaxRegisters) {
                error(name, "필드가 너무 많다(256개를 넘는다)");
            } else {
                Compiler tc(context, nullptr);
                tc.SetCurrentFile(name.file);
                Type fieldType = tc.ResolveType(member->token, false, member->arrayType, member->typeQualifier);
                if ((fieldType.Is(StaticType::Record) || fieldType.Is(StaticType::Array)) && !member->value) {
                    error(name, std::format("{} 변수는 초기값이 있어야 한다", tc.TypeName(fieldType)));
                }
                script.fields.push_back({symbol, static_cast<int>(script.fields.size()), fieldType, member});
            }
        } else if (member->kind == StmtKind::Const) {
            if (duplicateName(*member, symbol)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else {
                Type constType;
                Compiler evaluator(context, nullptr);
                evaluator.SetMemberOwner(owner);
                Value val = evaluator.EvalConst(*member, &script, &constType);
                script.constants.push_back(
                    {symbol, constType, val, 0, name.text, {}, name.file, name.line, member->isPrivate});
            }
        } else if (member->kind == StmtKind::ConstArray) {
            if (duplicateName(*member, symbol)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else {
                Compiler evaluator(context, nullptr);
                evaluator.SetMemberOwner(owner);
                ConstArrayInfo array = evaluator.EvalConstArray(*member, 0, &script);
                array.name = symbol;
                array.shortName = name.text;
                array.isPrivate = member->isPrivate;
                script.arrays.push_back(std::move(array));
            }
        } else if (member->kind == StmtKind::Signal) {
            if (duplicateName(*member, symbol)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else if (script.signals.size() > 0xFFFF) {
                error(name, "시그널이 너무 많다");
            } else {
                script.signals.push_back(symbol);
            }
        } else if (member->kind == StmtKind::Handler) {
            script.handlers.push_back(member);
        } else if (member->kind == StmtKind::State) {
            bool duplicate = false;
            for (const Stmt* state : script.states) {
                duplicate |= state->name.text == name.text;
            }
            if (duplicate) {
                error(name, std::format("이미 있는 상태다: {}", name.text));
            } else {
                script.states.push_back(member);
                script.stateInitial.push_back(merged->initial[m]);
            }
        }
    }
    context.scripts.push_back(std::move(script));
}

// on 핸들러의 이벤트 번호. 처음 나온 이벤트면 이벤트 표에 더한다. 인자의 타입이나 enum 타입이 앞서 나온 같은 이벤트와
// 다르면 오류이고 -1. enum 타입은 핸들러를 선언한 파일에서 푼다(CompileHandler 와 같다)
template <typename ErrorFn>
int EventIndex(const ModuleContext& context, ScriptInfo& info, const Stmt& handler, ErrorFn& error) {
    std::vector<ValueType> params;
    std::vector<std::string> paramEnums;
    for (const Param& param : handler.params) {
        params.push_back(param.type.kind == TokenKind::Identifier ? ValueType::Int
                                                                  : ToValueType(DeclaredType(param.type.kind)));
        std::optional<Type> type =
            ResolveMemberType(context, param.type, param.array, param.typeQualifier, handler.token.file, false);
        paramEnums.emplace_back(type && type->Is(StaticType::Enum) ? context.enums[type->index].name : std::string_view{});
    }
    for (size_t i = 0; i < info.events.size(); i++) {
        if (info.events[i].name == handler.name.text) {
            if (info.events[i].params != params || info.events[i].paramEnums != paramEnums) {
                error(handler.name, std::format("이벤트 {} 의 인자가 다른 상태의 것과 다르다", handler.name.text));
                return -1;
            }
            return static_cast<int>(i);
        }
    }
    info.events.push_back({std::string(handler.name.text), std::move(params), std::move(paramEnums)});
    return static_cast<int>(info.events.size() - 1);
}

// 스크립트마다 필드 초기값을 계산하고 핸들러를 컴파일해 Module::scripts 에 넣는다
void CompileScripts(ModuleContext& context, Module& module) {
    auto error = [&](const Token& at, std::string message) {
        context.AddError(at, std::move(message));
    };
    for (const ScriptContext& script : context.scripts) {
        ScriptInfo info;
        info.name = std::string(script.name);
        for (std::string_view signal : script.signals) {
            info.signals.push_back(std::string(signal));
        }
        for (const FieldContext& field : script.fields) {
            Value initial = Compiler(context, nullptr).FieldInitial(script, field);
            info.fields.push_back({std::string(field.name), ToValueType(field.type), initial});
        }
        // 핸들러 하나를 컴파일해 그 상태(state 가 nullptr 이면 모든 상태에 붙는 칸)의 자리에 넣는다
        auto addHandler = [&](StateInfo& slots, const Stmt* state, const Stmt& handler) {
            TokenKind kind = handler.token.kind;
            if (kind == TokenKind::KwOn) {
                int event = EventIndex(context, info, handler, error);
                if (event < 0) {
                    return;
                }
                slots.on.resize(info.events.size(), -1);
                if (slots.on[event] >= 0) {
                    error(handler.token, std::format("이미 있는 핸들러다: on {}", handler.name.text));
                    return;
                }
                slots.on[event] = context.AddProto(Compiler(context, nullptr).CompileHandler(script, state, handler));
                return;
            }
            int& slot = kind == TokenKind::KwEnter  ? slots.enter
                        : kind == TokenKind::KwExit ? slots.exit
                                                    : slots.update;
            if (slot >= 0) {
                error(handler.token, std::format("이미 있는 핸들러다: {}", handler.token.text));
                return;
            }
            slot = context.AddProto(Compiler(context, nullptr).CompileHandler(script, state, handler));
        };
        // 모든 상태에 붙는 핸들러를 먼저 컴파일한다
        for (const Stmt* handler : script.handlers) {
            addHandler(info.any, nullptr, *handler);
        }
        // ignore 는 이벤트 표가 다 모인 뒤에 푼다. 뒤 상태에서 처음 나온 이벤트도 막을 수 있게
        std::vector<std::pair<size_t, const Token*>> ignores;
        for (size_t i = 0; i < script.states.size(); i++) {
            const Stmt* state = script.states[i];
            StateInfo stateInfo{std::string(state->name.text)};
            if (script.stateInitial[i]) {
                if (info.initial >= 0) {
                    error(state->token, "initial 상태가 둘 이상이다");
                }
                info.initial = static_cast<int>(info.states.size());
            }
            for (const StmtPtr& handler : state->body) {
                if (handler->kind == StmtKind::Ignore) {
                    for (const Token& name : handler->names) {
                        ignores.emplace_back(info.states.size(), &name);
                    }
                    continue;
                }
                addHandler(stateInfo, state, *handler);
            }
            info.states.push_back(std::move(stateInfo));
        }
        // 이벤트 표가 다 모인 뒤 상태마다 길이를 맞춘다(뒤 상태에서 처음 나온 이벤트는 앞 상태에서 -1)
        for (StateInfo& state : info.states) {
            state.on.resize(info.events.size(), -1);
        }
        info.any.on.resize(info.events.size(), -1);
        for (const auto& [stateIndex, name] : ignores) {
            int event = -1;
            for (size_t e = 0; e < info.events.size(); e++) {
                if (info.events[e].name == name->text) {
                    event = static_cast<int>(e);
                }
            }
            if (event < 0) {
                error(*name, std::format("받지 않는 이벤트는 무시할 수 없다: {}", name->text));
                continue;
            }
            // ignore 는 스크립트 바로 아래(상속을 펼친 조상 포함)의 on 만 막는다. 다른 상태의 on 만 있으면 막을 것이 없다
            if (info.any.on[event] < 0) {
                error(*name, std::format("스크립트 바로 아래에 on 이 없는 이벤트는 무시할 수 없다: {}", name->text));
                continue;
            }
            int& slot = info.states[stateIndex].on[event];
            if (slot == kIgnoredHandler) {
                error(*name, std::format("이미 무시한 이벤트다: {}", name->text));
            } else if (slot >= 0) {
                error(*name, std::format("on {} 핸들러가 있는 상태에서는 {} 를 무시할 수 없다", name->text, name->text));
            } else {
                slot = kIgnoredHandler;
            }
        }
        if (!info.states.empty() && info.initial < 0) {
            error(script.decl->name, std::format("initial 상태가 없다: {}", DisplaySymbolName(script.name)));
        }
        info.constants = ExportConstants(script.constants, script.arrays, context.options.exportPrivateConstants);
        module.scripts.push_back(std::move(info));
    }
}

std::vector<ConstantInfo> ExportConstants(std::span<const ConstInfo> constants, std::span<const ConstArrayInfo> arrays,
                                          bool keepPrivate) {
    std::vector<ConstantInfo> out;
    for (const ConstInfo& c : constants) {
        if ((c.isPrivate && !keepPrivate) || c.type.Is(StaticType::Record) || c.name == kTickRateName) {
            continue;
        }
        out.push_back({std::string(c.name), ToValueType(c.type), c.value, -1});
    }
    for (const ConstArrayInfo& a : arrays) {
        if ((a.isPrivate && !keepPrivate) || a.recordIndex >= 0 || a.invalid) {
            continue;
        }
        out.push_back({std::string(a.name), ToValueType(a.elementType), Value::Nil(), a.arrayIndex});
    }
    return out;
}

}  // namespace loom::detail
