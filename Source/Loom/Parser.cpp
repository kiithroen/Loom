#include "Loom/Parser.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <utility>


namespace loom {
namespace {

// 결합력(binding power). 클수록 단단히 붙는다. 순서는 Docs/compiler.md "파서"
enum Precedence : int {
    kNone = 0,
    kTernary,     // ?:          오른쪽 결합
    kOr,          // ||
    kAnd,         // &&
    kEquality,    // == !=
    kComparison,  // < <= > >=
    kTerm,        // + -
    kFactor,      // * / %
    kUnary,       // ! -         앞에 붙는다
    kPostfix,     // () . []     뒤에 붙는다
};

// 토큰이 왼쪽 식 뒤에 올 때(중위·후위)의 결합력. 식을 이어 갈 수 없는 토큰이면 kNone
int InfixPrecedence(TokenKind kind) {
    switch (kind) {
        case TokenKind::Question: return kTernary;
        case TokenKind::OrOr: return kOr;
        case TokenKind::AndAnd: return kAnd;
        case TokenKind::EqualEqual:
        case TokenKind::BangEqual: return kEquality;
        case TokenKind::Less:
        case TokenKind::LessEqual:
        case TokenKind::Greater:
        case TokenKind::GreaterEqual: return kComparison;
        case TokenKind::Plus:
        case TokenKind::Minus: return kTerm;
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent: return kFactor;
        case TokenKind::LeftParen:
        case TokenKind::Dot:
        case TokenKind::LeftBracket: return kPostfix;
        default: return kNone;
    }
}

bool IsModifier(TokenKind kind) {
    return kind == TokenKind::KwPublic || kind == TokenKind::KwPrivate || kind == TokenKind::KwOverride;
}

// 수식어에 조사를 붙인 꼴. 진단 문장의 주어("private 는")와 목적어("private 를") 자리에 쓴다
std::string_view ModifierTopic(TokenKind kind) {
    return kind == TokenKind::KwPublic ? "public 은" : kind == TokenKind::KwPrivate ? "private 는" : "override 는";
}
std::string_view ModifierObject(TokenKind kind) {
    return kind == TokenKind::KwPublic ? "public 을" : kind == TokenKind::KwPrivate ? "private 를" : "override 를";
}

// 수식어를 붙일 수 없는 자리의 진단. 붙일 수 있는 곳을 함께 알린다
std::string ModifierPlacement(TokenKind kind) {
    if (kind == TokenKind::KwOverride) {
        return "override 는 스크립트 바로 아래의 필드·함수·상태·핸들러(on, update)에만 쓸 수 있다";
    }
    return std::format("{} 맨 바깥 선언과 스크립트의 필드·함수·상수·시그널에만 쓸 수 있다", ModifierTopic(kind));
}

bool IsValueTypeKeyword(TokenKind kind) {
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
        case TokenKind::KwColor: return true;
        default: return false;
    }
}

bool IsStatementStart(TokenKind kind) {
    if (IsValueTypeKeyword(kind)) {
        return true;
    }
    switch (kind) {
        case TokenKind::KwVar:
        case TokenKind::KwVoid:
        case TokenKind::KwReturn:
        case TokenKind::KwWait:
        case TokenKind::KwTrack:
        case TokenKind::KwWatch:
        case TokenKind::KwDefer:
        case TokenKind::KwGo:
        case TokenKind::KwEmit:
        case TokenKind::KwSignal:
        case TokenKind::KwRecord:
        case TokenKind::KwNamespace:
        case TokenKind::KwPrivate:
        case TokenKind::KwPublic:
        case TokenKind::KwOverride:
        case TokenKind::KwScript:
        case TokenKind::KwInitial:
        case TokenKind::KwState:
        case TokenKind::KwEnter:
        case TokenKind::KwExit:
        case TokenKind::KwUpdate:
        case TokenKind::KwOn:
        case TokenKind::KwIgnore:
        case TokenKind::KwConst:
        case TokenKind::KwEnum:
        case TokenKind::KwIf:
        case TokenKind::KwWhile:
        case TokenKind::KwFor:
        case TokenKind::KwSwitch:
        case TokenKind::KwBreak:
        case TokenKind::KwContinue: return true;
        default: return false;
    }
}

bool IsAssignOperator(TokenKind kind) {
    switch (kind) {
        case TokenKind::Equal:
        case TokenKind::PlusEqual:
        case TokenKind::MinusEqual:
        case TokenKind::StarEqual:
        case TokenKind::SlashEqual: return true;
        default: return false;
    }
}

StmtPtr MakeStmt(StmtKind kind, const Token& token) {
    auto stmt = std::make_unique<Stmt>();
    stmt->kind = kind;
    stmt->token = token;
    return stmt;
}

ExprPtr MakeExpr(ExprKind kind, const Token& token) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    expr->token = token;
    return expr;
}

// 오류 메시지의 뒷부분. "무엇이 왔는지" 를 보인다
std::string Found(const Token& token) {
    if (token.kind == TokenKind::Eof) {
        return "파일이 끝났다";
    }
    return std::format("'{}' 가 왔다", token.text);
}

}  // namespace

Parser::Parser(std::vector<Token> tokens, std::string file) : tokens_(std::move(tokens)), file_(std::move(file)) {}

bool Parser::AtEnd() const { return Check(TokenKind::Eof); }

const Token& Parser::Advance() {
    const Token& token = tokens_[current_];
    if (token.kind != TokenKind::Eof) {
        current_++;
    }
    return token;
}

bool Parser::Match(TokenKind kind) {
    if (!Check(kind)) {
        return false;
    }
    Advance();
    return true;
}

const Token& Parser::Expect(TokenKind kind, std::string_view what) {
    if (failed_) {
        return Peek();
    }
    if (!Check(kind)) {
        Fail(Peek(), std::format("{} 와야 하는데 {}", what, Found(Peek())));
        return Peek();
    }
    return Advance();
}

// 진단을 남기고 실패 상태로 표시한다. 렉서가 만든 Error 토큰에서 걸렸으면 렉서의 메시지를 그대로 쓴다
void Parser::Fail(const Token& at, std::string message) {
    if (failed_) {
        return;
    }
    Report(at, std::move(message));
    failed_ = true;
}

// 진단만 남긴다. 실패로 표시하지 않으므로 Recover 가 문장 경계를 다시 찾지 않는다. 이미 먹은 문장 끝 뒤의 다음 문장을 버리지 않게 한다
void Parser::Report(const Token& at, std::string message) {
    if (at.kind == TokenKind::Error) {
        message = std::string(at.text);
    }
    diagnostics_.push_back({at.line, at.column, std::move(message), {}, {}, file_});
}

// 공황 모드 복구: 문장 경계까지 토큰을 버린다. 한 오류가 뒤따르는 엉뚱한 오류를 줄줄이 만들지 않게 한다.
// 경계는 ';' 를 먹은 뒤, 또는 문장을 여는 키워드나 블록을 닫는 '}' 앞(먹지 않는다)이다.
// 키워드 앞에서 멈춰야 ';' 를 빠뜨린 문장 다음 줄의 선언이 살아남는다
// 버리다 만난 '{ … }' 는 짝을 맞춰 통째로 버리고, 블록이 끝난 곳을 문장 경계로 본다.
// 안 그러면 짝이 되는 '}' 가 남아 "짝이 없는 '}'" 가 하나 더 난다(if a { … })
void Parser::Synchronize() {
    while (!AtEnd()) {
        if (Check(TokenKind::RightBrace) || IsStatementStart(Peek().kind)) {
            return;
        }
        if (Check(TokenKind::LeftBrace)) {
            SkipBlock();
            return;
        }
        if (Advance().kind == TokenKind::Semicolon) {
            return;
        }
    }
}

// open 자리의 '{' 로 돌아가 짝이 맞는 '}' 까지 버린다. 블록 안 어디서 걸렸든 같은 곳에서 끝난다
void Parser::SkipBlockFrom(size_t open) {
    current_ = open;
    SkipBlock();
}

void Parser::SkipBlock() {
    int depth = 0;
    do {
        TokenKind kind = Advance().kind;
        if (kind == TokenKind::LeftBrace) {
            depth++;
        } else if (kind == TokenKind::RightBrace) {
            depth--;
        }
    } while (depth > 0 && !AtEnd());
}

StmtPtr Parser::TopLevelStatement() {
    // 맨 바깥의 '}' 는 닫을 블록이 없다. 넘기지 않으면 복구가 '}' 앞에서 멈춰 같은 자리를 맴돈다
    if (Check(TokenKind::RightBrace)) {
        const Token& brace = Advance();
        diagnostics_.push_back({brace.line, brace.column, "짝이 없는 '}'", {}, {}, file_});
        return nullptr;
    }
    atTopLevel_ = true;
    return Statement();
}

std::vector<StmtPtr> Parser::Program() {
    std::vector<StmtPtr> program;
    bool seenNamespace = false;
    bool seenOther = false;
    while (!AtEnd()) {
        if (StmtPtr stmt = TopLevelStatement()) {
            if (stmt->kind == StmtKind::Namespace) {
                if (seenNamespace || seenOther) {
                    diagnostics_.push_back(
                        {stmt->token.line, stmt->token.column, "namespace 는 파일 맨 앞에서 한 번만 선언할 수 있다", {}, {}, file_});
                    continue;
                }
                seenNamespace = true;
            } else {
                seenOther = true;
            }
            program.push_back(std::move(stmt));
        }
    }
    return program;
}

StmtPtr Parser::Statement() { return Recover(&Parser::ParseStatement); }

StmtPtr Parser::Recover(StmtPtr (Parser::*parse)()) {
    size_t start = current_;
    StmtPtr stmt = (this->*parse)();
    if (failed_) {
        failed_ = false;
        Synchronize();
        // 문장의 첫 토큰에서 걸려 복구가 제자리에 멈췄으면(예: 아직 모르는 키워드) 그 토큰을 버린다. 안 그러면 같은 자리를 맴돈다
        if (current_ == start && !AtEnd()) {
            Advance();
        }
        return nullptr;
    }
    return stmt;
}

// 문장은 첫 토큰으로 갈래를 정한다(재귀 하강). 키워드가 아니면 식으로 시작하는 문장이다
StmtPtr Parser::ParseStatement() {
    bool topLevel = std::exchange(atTopLevel_, false);  // 이 문장 안의 문장들은 맨 바깥이 아니다
    DepthGuard depth(*this);
    if (!depth.ok) {
        Fail(Peek(), std::format("문장과 식이 너무 깊게 겹쳤다({}단을 넘는다)", kMaxParseDepth));
        return nullptr;
    }
    switch (Peek().kind) {
        case TokenKind::LeftBrace: return ParseBlock();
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
        case TokenKind::KwVar:
        case TokenKind::KwVoid: return ParseVar(topLevel);
        case TokenKind::KwConst: return ParseConst();
        case TokenKind::KwReturn: return ParseReturn();
        case TokenKind::KwWait: return ParseWait();
        case TokenKind::KwTrack: return ParseTrack();
        case TokenKind::KwWatch: return ParseWatch();
        case TokenKind::KwDefer: return ParseDefer();
        case TokenKind::KwGo: return ParseGo();
        case TokenKind::KwEmit: return ParseNamed(StmtKind::Emit, "시그널 이름이");
        case TokenKind::KwNamespace: return ParseNamespace(topLevel);
        case TokenKind::KwPrivate:
        case TokenKind::KwPublic: return ParseVisibility(topLevel);
        case TokenKind::KwOverride:
            Fail(Advance(), ModifierPlacement(TokenKind::KwOverride));
            return nullptr;
        case TokenKind::KwEnum: return ParseEnum(topLevel);
        case TokenKind::KwRecord: return ParseRecord(topLevel);
        case TokenKind::KwScript: return ParseScript(topLevel);
        case TokenKind::KwIf: return ParseIf();
        case TokenKind::KwWhile: return ParseWhile();
        case TokenKind::KwFor: return ParseFor();
        case TokenKind::KwSwitch: return ParseSwitch();
        case TokenKind::KwBreak:
        case TokenKind::KwContinue: return ParseJump();
        default:
            if (StartsUserTypeDeclaration()) {
                return ParseVar(topLevel);
            }
            return ParseSimpleStatement();
    }
}

// 안쪽 문장의 오류는 그 문장에서 복구하고(Statement), 블록은 '}' 까지 이어 읽는다
StmtPtr Parser::ParseBlock() {
    StmtPtr block = MakeStmt(StmtKind::Block, Advance());
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        if (StmtPtr stmt = Statement()) {
            block->body.push_back(std::move(stmt));
        }
    }
    Expect(TokenKind::RightBrace, "'}' 가");
    return block;
}

// int x = 1;  int x;  var x = 1;  (var 는 초기값이 있어야 한다)
// 타입과 이름 뒤에 '(' 가 오면 함수 선언이다: int Add(int a, int b) { … }
StmtPtr Parser::ParseVar(bool topLevel) {
    Token qualifier{};
    Token type{};
    ParseTypeRef(qualifier, type);
    bool array = MatchArraySuffix(type);
    const Token& name = Expect(TokenKind::Identifier, "이름이");
    if (Check(TokenKind::LeftParen)) {
        if (!topLevel) {
            Fail(name, "함수는 맨 바깥에서만 선언할 수 있다");
            return nullptr;
        }
        return ParseFunction(type, array, name, qualifier);
    }
    return ParseVarRest(type, array, name, qualifier);
}

// 타입 바로 뒤의 [] (표 참조 타입 int[]). 있으면 먹고 true. var·void 에는 붙일 수 없다
bool Parser::MatchArraySuffix(const Token& type) {
    if (!Check(TokenKind::LeftBracket) || Peek(1).kind != TokenKind::RightBracket) {
        return false;
    }
    Advance();
    Advance();
    if (type.kind == TokenKind::KwVar || type.kind == TokenKind::KwVoid) {
        Fail(type, std::format("{} 에는 [] 를 붙일 수 없다", type.text));
    }
    return true;
}

// 이름으로 적은 타입(record·enum, 한정 이름 Ns.Type 포함)의 선언으로 시작하는가: Wave w, Wave[] waves, Ns.Wave w, Ns.Wave[] waves
bool Parser::StartsUserTypeDeclaration(size_t offset) const {
    if (Peek(offset).kind != TokenKind::Identifier) {
        return false;
    }
    size_t afterType = offset + 1;
    if (Peek(offset + 1).kind == TokenKind::Dot && Peek(offset + 2).kind == TokenKind::Identifier) {
        afterType = offset + 3;
    }
    return Peek(afterType).kind == TokenKind::Identifier ||
           (Peek(afterType).kind == TokenKind::LeftBracket && Peek(afterType + 1).kind == TokenKind::RightBracket &&
            Peek(afterType + 2).kind == TokenKind::Identifier);
}

// 타입 토큰 하나 또는 한정 타입(Ns.Type)을 읽는다
void Parser::ParseTypeRef(Token& outQualifier, Token& outType) {
    if (Peek().kind == TokenKind::Identifier && Peek(1).kind == TokenKind::Dot && Peek(2).kind == TokenKind::Identifier) {
        outQualifier = Advance();
        Advance();  // '.'
        outType = Advance();
        return;
    }
    outQualifier = {};
    outType = Advance();
}

// namespace 이름;  파일 맨 앞 네임스페이스 선언
StmtPtr Parser::ParseNamespace(bool topLevel) {
    const Token& keyword = Advance();
    if (!topLevel) {
        Fail(keyword, "namespace 는 맨 바깥에서만 선언할 수 있다");
        return nullptr;
    }
    // 이름 자리의 키워드나 점(Ns.Inner)에서는 그 줄의 ';' 까지 버린다. 복구가 키워드 앞에 멈춰 엉뚱한 오류가 잇따르지 않게 한다.
    // 문장 끝을 직접 먹었으므로 Report 로 남긴다(Fail 이면 복구가 다음 문장까지 버린다)
    const bool dotted = Check(TokenKind::Identifier) && Peek(1).kind == TokenKind::Dot;
    if (!Check(TokenKind::Identifier) || dotted) {
        Report(dotted ? Peek(1) : Peek(), dotted ? std::string("네임스페이스 이름에는 점을 쓸 수 없다(중첩 네임스페이스는 없다)")
                                          : std::format("네임스페이스 이름이 와야 하는데 {}", Found(Peek())));
        while (!AtEnd() && Peek().line == keyword.line && !Match(TokenKind::Semicolon)) {
            Advance();
        }
        return nullptr;
    }
    StmtPtr stmt = MakeStmt(StmtKind::Namespace, keyword);
    stmt->name = Advance();
    Expect(TokenKind::Semicolon, "';' 가");
    return stmt;
}

// public·private 가 붙은 맨 바깥 선언(script, enum, record, const, 함수). public 은 적지 않은 것(전역)과 같다
StmtPtr Parser::ParseVisibility(bool topLevel) {
    const Token& mod = Advance();
    if (!topLevel) {
        Fail(mod, ModifierPlacement(mod.kind));
        return nullptr;
    }
    StmtPtr decl;
    switch (Peek().kind) {
        case TokenKind::KwScript: decl = ParseScript(true); break;
        case TokenKind::KwConst: decl = ParseConst(); break;
        case TokenKind::KwEnum: decl = ParseEnum(true); break;
        case TokenKind::KwRecord: decl = ParseRecord(true); break;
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
            decl = ParseVar(true);
            break;
        case TokenKind::KwNamespace:
            Fail(mod, std::format("namespace 에는 {} 붙일 수 없다", ModifierObject(mod.kind)));
            return nullptr;
        case TokenKind::KwOverride:
            Fail(Advance(), ModifierPlacement(TokenKind::KwOverride));
            return nullptr;
        default:
            if (StartsUserTypeDeclaration()) {
                decl = ParseVar(true);
                break;
            }
            Fail(mod, std::format("{} 뒤에 선언이 와야 하는데 {}", mod.text, Found(Peek())));
            return nullptr;
    }
    if (!decl) {
        return nullptr;
    }
    if (decl->kind == StmtKind::Var) {
        Fail(mod, std::format("{} 변수 선언에 쓸 수 없다", ModifierTopic(mod.kind)));
        return nullptr;
    }
    decl->isPrivate = mod.kind == TokenKind::KwPrivate;
    return decl;
}

// 수식어를 붙일 수 없는 멤버 자리(상태 안, enum 멤버, record 필드)의 public·private·override 는 오류로 남기되 실패로 표시하지 않고
// 그 토큰만 버린다. 뒤의 멤버는 그대로 읽혀 오류가 하나로 끝난다
bool Parser::SkipMisplacedModifier() {
    if (!IsModifier(Peek().kind)) {
        return false;
    }
    const Token& mod = Advance();
    Report(mod, ModifierPlacement(mod.kind));
    return true;
}

// 지금 토큰이 공개 범위를 붙일 수 있는 스크립트 멤버(필드·함수·상수·시그널)로 시작하는가
bool Parser::StartsNamedMember() const {
    const TokenKind first = Peek().kind;
    if (IsValueTypeKeyword(first)) {
        return true;
    }
    switch (first) {
        case TokenKind::KwVar:
        case TokenKind::KwVoid:
        case TokenKind::KwConst:
        case TokenKind::KwSignal: return true;
        default: return StartsUserTypeDeclaration();
    }
}

// 타입과 이름 뒤: [= 초기값] ;
StmtPtr Parser::ParseVarRest(const Token& type, bool array, const Token& name, const Token& qualifier) {
    if (type.kind == TokenKind::KwVoid) {
        Fail(name, "void 변수는 없다. void 는 함수의 반환 타입에만 쓴다");
        return nullptr;
    }
    StmtPtr var = MakeStmt(StmtKind::Var, type);
    var->name = name;
    var->typeQualifier = qualifier;
    var->arrayType = array;
    if (Match(TokenKind::Equal)) {
        var->value = ParseExpr(kNone);
    } else if (var->token.kind == TokenKind::KwVar) {
        Fail(Peek(), "var 는 초기값이 있어야 한다");
        return nullptr;
    }
    Expect(TokenKind::Semicolon, "';' 가");
    return var;
}

// const 타입 이름 = 상수식;
StmtPtr Parser::ParseConst() {
    Advance();  // const
    const Token& first = Peek();
    if (first.kind == TokenKind::KwVar) {
        Fail(first, "const 에는 var 를 쓸 수 없다. 타입을 적는다");
    }
    if (first.kind == TokenKind::KwVoid) {
        Fail(first, "void 상수는 없다");
    }
    bool isUserType = first.kind == TokenKind::Identifier;
    if (!IsValueTypeKeyword(first.kind) && !isUserType) {
        Fail(first, std::format("상수 타입이 와야 하는데 {}", Found(first)));
    }
    Token qualifier{};
    Token type{};
    ParseTypeRef(qualifier, type);
    if (Match(TokenKind::LeftBracket)) {
        Expect(TokenKind::RightBracket, "']' 가");
        const Token& name = Expect(TokenKind::Identifier, "이름이");
        Expect(TokenKind::Equal, "'=' 가");
        size_t open = current_;
        Expect(TokenKind::LeftBrace, "'{' 가");
        if (failed_) {
            return nullptr;
        }
        StmtPtr stmt = MakeStmt(StmtKind::ConstArray, type);
        stmt->name = name;
        stmt->typeQualifier = qualifier;
        if (!Check(TokenKind::RightBrace)) {
            do {
                if (Check(TokenKind::RightBrace)) {
                    break;
                }
                stmt->cases.push_back(Check(TokenKind::LeftBrace) ? ParseRecordInit() : ParseExpr(kNone));
                if (failed_) {
                    break;
                }
            } while (Match(TokenKind::Comma));
        }
        if (failed_) {
            // 요소 안 어디서 걸렸든 배열을 연 '{' 로 돌아가 짝이 맞는 '}' 까지 통째로 버린다
            SkipBlockFrom(open);
            Match(TokenKind::Semicolon);
            return nullptr;
        }
        Expect(TokenKind::RightBrace, "'}' 가");
        Expect(TokenKind::Semicolon, "';' 가");
        return stmt;
    }
    const Token& name = Expect(TokenKind::Identifier, "이름이");
    Expect(TokenKind::Equal, "'=' 가");
    ExprPtr value = Check(TokenKind::LeftBrace) ? ParseRecordInit() : ParseExpr(kNone);
    Expect(TokenKind::Semicolon, "';' 가");
    StmtPtr stmt = MakeStmt(StmtKind::Const, type);
    stmt->name = name;
    stmt->typeQualifier = qualifier;
    stmt->value = std::move(value);
    return stmt;
}

// (타입 인자, …). 함수와 on 핸들러가 쓴다
void Parser::ParseParams(Stmt& owner) {
    Expect(TokenKind::LeftParen, "'(' 가");
    if (!Check(TokenKind::RightParen)) {
        do {
            const Token& first = Peek();
            if (first.kind == TokenKind::KwVar) {
                diagnostics_.push_back(
                    {first.line, first.column, "var 는 지역 변수에만 쓸 수 있다. 인자 타입을 적는다", {}, {}, file_});
            }
            if (!IsValueTypeKeyword(first.kind) && first.kind != TokenKind::Identifier &&
                first.kind != TokenKind::KwVar) {
                Fail(first, std::format("인자 타입이 와야 하는데 {}", Found(first)));
                return;
            }
            Token qualifier{};
            Token type{};
            ParseTypeRef(qualifier, type);
            bool array = MatchArraySuffix(type);
            owner.params.push_back({type, Expect(TokenKind::Identifier, "인자 이름이"), array, qualifier});
        } while (Match(TokenKind::Comma));
    }
    Expect(TokenKind::RightParen, "')' 가");
}

// 반환타입 이름(타입 인자, …) { 몸통 }. 인자에는 타입을 꼭 적는다.
// C# 처럼 var 는 지역 변수에만 쓴다. 인자와 반환값에는 추론할 초기값이 없다
StmtPtr Parser::ParseFunction(const Token& returnType, bool returnsArray, const Token& name, const Token& returnQualifier) {
    if (returnType.kind == TokenKind::KwVar) {
        // 선언의 모양은 맞으니 진단만 남기고 이어 읽는다(뒤따르는 오류가 생기지 않게)
        diagnostics_.push_back(
            {returnType.line, returnType.column, "var 는 지역 변수에만 쓸 수 있다. 반환 타입을 적는다", {}, {}, file_});
    }
    StmtPtr fn = MakeStmt(StmtKind::Function, returnType);
    fn->name = name;
    fn->typeQualifier = returnQualifier;
    fn->arrayType = returnsArray;
    ParseParams(*fn);
    if (!Check(TokenKind::LeftBrace)) {
        Fail(Peek(), std::format("함수 몸통 '{{' 가 와야 하는데 {}", Found(Peek())));
        return nullptr;
    }
    fn->branch = ParseBlock();
    return fn;
}

StmtPtr Parser::ParseReturn() {
    StmtPtr ret = MakeStmt(StmtKind::Return, Advance());
    if (!Check(TokenKind::Semicolon)) {
        ret->value = ParseExpr(kNone);
    }
    Expect(TokenKind::Semicolon, "';' 가");
    return ret;
}

// enum 이름 { 멤버 [= 상수식], ... }. 맨 바깥에만 온다
StmtPtr Parser::ParseEnum(bool topLevel) {
    const Token& keyword = Advance();
    if (!topLevel) {
        Fail(keyword, "enum 은 맨 바깥에서만 선언할 수 있다");
        return nullptr;
    }
    StmtPtr e = MakeStmt(StmtKind::Enum, keyword);
    e->name = Expect(TokenKind::Identifier, "enum 이름이");
    Expect(TokenKind::LeftBrace, "'{' 가");
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        if (SkipMisplacedModifier()) {
            continue;
        }
        const Token& memberName = Expect(TokenKind::Identifier, "enum 멤버 이름이");
        StmtPtr member = MakeStmt(StmtKind::Const, memberName);
        member->name = memberName;
        if (Match(TokenKind::Equal)) {
            member->value = ParseExpr(kNone);
        }
        e->body.push_back(std::move(member));
        if (!Match(TokenKind::Comma)) {
            break;
        }
    }
    // 빈 본문은 '}' 까지 먹은 뒤 Report 로 남긴다(복구가 다음 문장을 버리지 않게)
    const Token& close = Peek();
    Expect(TokenKind::RightBrace, "'}' 가");
    if (e->body.empty() && !failed_) {
        Report(close, "enum 에는 멤버가 하나 이상 있어야 한다");
        return nullptr;
    }
    return e;
}

// record 이름 { 타입 필드; ... }. 맨 바깥에만 온다
StmtPtr Parser::ParseRecord(bool topLevel) {
    const Token& keyword = Advance();
    if (!topLevel) {
        Fail(keyword, "record 는 맨 바깥에서만 선언할 수 있다");
        return nullptr;
    }
    StmtPtr rec = MakeStmt(StmtKind::Record, keyword);
    rec->name = Expect(TokenKind::Identifier, "record 이름이");
    size_t open = current_;
    Expect(TokenKind::LeftBrace, "'{' 가");
    if (failed_) {
        return nullptr;
    }
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        if (SkipMisplacedModifier()) {
            continue;
        }
        const Token& first = Peek();
        if (!IsValueTypeKeyword(first.kind) && first.kind != TokenKind::Identifier) {
            Fail(first, std::format("필드 타입이 와야 하는데 {}", Found(first)));
            break;
        }
        Token qualifier{};
        Token type{};
        ParseTypeRef(qualifier, type);
        const Token& fieldName = Expect(TokenKind::Identifier, "필드 이름이");
        Expect(TokenKind::Semicolon, "';' 가");
        if (failed_) {
            break;
        }
        rec->params.push_back({type, fieldName, false, qualifier});
    }
    if (failed_) {
        SkipBlockFrom(open);
        return nullptr;
    }
    const Token& close = Peek();
    Expect(TokenKind::RightBrace, "'}' 가");
    if (rec->params.empty() && !failed_) {
        Report(close, "record 에는 필드가 하나 이상 있어야 한다");
        return nullptr;
    }
    return rec;
}

// script 이름 [: 상속할 스크립트] { 필드와 상태 }. 맨 바깥에만 온다. 멤버마다 오류를 복구한다(한 멤버의 오류가 스크립트 전체를 버리지 않게)
StmtPtr Parser::ParseScript(bool topLevel) {
    const Token& keyword = Advance();
    if (!topLevel) {
        Fail(keyword, "script 는 맨 바깥에서만 선언할 수 있다");
        return nullptr;
    }
    StmtPtr script = MakeStmt(StmtKind::Script, keyword);
    script->name = Expect(TokenKind::Identifier, "스크립트 이름이");
    if (Match(TokenKind::Colon)) {
        if (Peek().kind == TokenKind::Identifier && Peek(1).kind == TokenKind::Dot) {
            script->baseQualifier = Advance();
            Advance();  // '.'
        }
        script->base = Expect(TokenKind::Identifier, "상속할 스크립트 이름이");
    }
    Expect(TokenKind::LeftBrace, "'{' 가");
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        // 수식어(public·private·override)는 멤버 복구(Recover) 밖에서 먹는다. 안에서 먹으면 복구가 뒤 토큰에서 제자리 걸음을 못 알아봐
        // 같은 오류가 두 번 난다. 잘못 붙은 수식어는 진단하고 그 토큰만 버려 뒤의 멤버를 살린다
        const Token* visibility = nullptr;
        const Token* override_ = nullptr;
        while (IsModifier(Peek().kind)) {
            const Token& mod = Advance();
            const Token*& seen = mod.kind == TokenKind::KwOverride ? override_ : visibility;
            if (seen) {
                Report(mod, mod.kind == TokenKind::KwOverride ? "override 를 두 번 적었다"
                                                             : "공개 범위는 public·private 가운데 하나만 적는다");
            } else {
                seen = &mod;
            }
        }
        const TokenKind next = Peek().kind;
        const bool named = StartsNamedMember();  // 필드·함수·상수·시그널
        const bool replaceable = next == TokenKind::KwInitial || next == TokenKind::KwState ||
                                 next == TokenKind::KwOn || next == TokenKind::KwUpdate;  // 상태와 모든 상태에 붙는 핸들러
        if (!named && !replaceable) {
            if (visibility) {
                Report(*visibility, ModifierPlacement(visibility->kind));
            }
            if (override_) {
                Report(*override_, ModifierPlacement(TokenKind::KwOverride));
            }
            if (visibility || override_) {
                continue;
            }
        }
        if (visibility && !named) {
            Report(*visibility, ModifierPlacement(visibility->kind));
            visibility = nullptr;
        }
        if (override_ && (next == TokenKind::KwConst || next == TokenKind::KwSignal)) {
            Report(*override_, std::format("{} 에는 override 를 쓸 수 없다. 스크립트의 상수와 시그널은 자손이 바꿀 수 없다",
                                           Peek().text));
            override_ = nullptr;
        }
        if (override_ && visibility) {
            Report(*visibility, "override 에는 public·private 를 함께 적지 않는다. 공개 범위는 바꾸는 대상을 따른다");
            visibility = nullptr;
        }
        if (StmtPtr member = Recover(&Parser::ParseScriptMember)) {
            // 필드·함수·상수·시그널은 public·override 를 적지 않으면 private 다. override 는 바꾸는 대상(공용)을 따른다
            const bool namedKind = member->kind == StmtKind::Var || member->kind == StmtKind::Function ||
                                   member->kind == StmtKind::Const || member->kind == StmtKind::ConstArray ||
                                   member->kind == StmtKind::Signal;
            member->isOverride = override_ != nullptr;
            member->isPrivate =
                namedKind && !override_ && !(visibility && visibility->kind == TokenKind::KwPublic);
            script->body.push_back(std::move(member));
        }
    }
    Expect(TokenKind::RightBrace, "'}' 가");
    return script;
}

// 필드(int hp = 3;), 함수(int Twice(int x) { … }), 시그널, 모든 상태에 붙는 핸들러(update, on) 또는 상태
StmtPtr Parser::ParseScriptMember() {
    switch (Peek().kind) {
        case TokenKind::KwUpdate:
        case TokenKind::KwOn: return ParseHandler();
        case TokenKind::KwEnter:
        case TokenKind::KwExit:
        case TokenKind::KwIgnore: {
            // 오류를 남기되 핸들러는 끝까지 읽어 버린다. 몸통의 '{' 에서 오류가 또 나지 않게
            const Token& keyword = Peek();
            diagnostics_.push_back({keyword.line, keyword.column, std::format("{} 는 상태 안에만 둘 수 있다", keyword.text), {}, {}, file_});
            ParseHandler();
            return nullptr;
        }
        case TokenKind::KwInitial:
        case TokenKind::KwState: return ParseState();
        case TokenKind::KwSignal: return ParseNamed(StmtKind::Signal, "시그널 이름이");
        case TokenKind::KwConst: return ParseConst();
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
        case TokenKind::KwVar:
        case TokenKind::KwVoid: {
            const Token& type = Advance();
            bool array = MatchArraySuffix(type);
            const Token& name = Expect(TokenKind::Identifier, "이름이");
            if (Check(TokenKind::LeftParen)) {
                return ParseFunction(type, array, name);
            }
            return ParseVarRest(type, array, name);
        }
        default:
            if (StartsUserTypeDeclaration()) {
                Token qualifier{};
                Token type{};
                ParseTypeRef(qualifier, type);
                bool array = MatchArraySuffix(type);
                const Token& name = Advance();
                if (Check(TokenKind::LeftParen)) {
                    return ParseFunction(type, array, name, qualifier);
                }
                return ParseVarRest(type, array, name, qualifier);
            }
            Fail(Peek(), std::format("스크립트에는 필드, 함수, 시그널, 핸들러(update, on), 상태만 둘 수 있는데 {}", Found(Peek())));
            return nullptr;
    }
}

// [initial] state 이름 { 핸들러 }
StmtPtr Parser::ParseState() {
    const Token& first = Peek();
    bool initial = Match(TokenKind::KwInitial);
    if (initial && Check(TokenKind::KwOverride)) {
        Fail(Peek(), "override 는 initial 앞에 적는다(override initial state 이름)");
        return nullptr;
    }
    const Token& keyword = Expect(TokenKind::KwState, "state 가");
    StmtPtr state = MakeStmt(StmtKind::State, initial ? first : keyword);
    state->name = Expect(TokenKind::Identifier, "상태 이름이");
    Expect(TokenKind::LeftBrace, "'{' 가");
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        if (SkipMisplacedModifier()) {
            continue;
        }
        if (StmtPtr handler = Recover(&Parser::ParseHandler)) {
            state->body.push_back(std::move(handler));
        }
    }
    Expect(TokenKind::RightBrace, "'}' 가");
    return state;
}

// enter { … }  exit { … }  update { … }  on 이벤트 { … }  ignore 이벤트, …;
StmtPtr Parser::ParseHandler() {
    switch (Peek().kind) {
        case TokenKind::KwEnter:
        case TokenKind::KwExit:
        case TokenKind::KwUpdate: {
            StmtPtr handler = MakeStmt(StmtKind::Handler, Advance());
            if (!Check(TokenKind::LeftBrace)) {
                Fail(Peek(), std::format("핸들러 몸통 '{{' 가 와야 하는데 {}", Found(Peek())));
                return nullptr;
            }
            handler->branch = ParseBlock();
            return handler;
        }
        // ignore 이벤트, …;
        case TokenKind::KwIgnore: {
            StmtPtr ignore = MakeStmt(StmtKind::Ignore, Advance());
            do {
                ignore->names.push_back(Expect(TokenKind::Identifier, "이벤트 이름이"));
            } while (Match(TokenKind::Comma));
            Expect(TokenKind::Semicolon, "';' 가");
            return ignore;
        }
        // on 이벤트 { … }  on 이벤트(타입 인자, …) { … }
        case TokenKind::KwOn: {
            StmtPtr handler = MakeStmt(StmtKind::Handler, Advance());
            handler->name = Expect(TokenKind::Identifier, "이벤트 이름이");
            if (Check(TokenKind::LeftParen)) {
                ParseParams(*handler);
            }
            if (!Check(TokenKind::LeftBrace)) {
                Fail(Peek(), std::format("핸들러 몸통 '{{' 가 와야 하는데 {}", Found(Peek())));
                return nullptr;
            }
            handler->branch = ParseBlock();
            return handler;
        }
        default:
            Fail(Peek(), std::format("상태에는 핸들러(enter, exit, update, on)와 ignore 만 둘 수 있는데 {}", Found(Peek())));
            return nullptr;
    }
}

// 키워드 이름;  (signal Arrived;  emit Arrived;)
StmtPtr Parser::ParseNamed(StmtKind kind, std::string_view what) {
    StmtPtr stmt = MakeStmt(kind, Advance());
    stmt->name = Expect(TokenKind::Identifier, what);
    Expect(TokenKind::Semicolon, "';' 가");
    return stmt;
}

// go 상태이름;
StmtPtr Parser::ParseGo() {
    StmtPtr go = MakeStmt(StmtKind::Go, Advance());
    go->name = Expect(TokenKind::Identifier, "상태 이름이");
    Expect(TokenKind::Semicolon, "';' 가");
    return go;
}

// wait 틱수;
// wait n;  wait 시그널;  은 Wait 문장이다. until 이 붙으면 식(ExprKind::Wait)이고 그것을 식 문장으로 둔다
StmtPtr Parser::ParseWait() {
    const Token& token = Advance();
    ExprPtr ticks;
    if (!Check(TokenKind::KwUntil)) {
        ticks = ParseExpr(kNone);
    }
    if (ticks && !Check(TokenKind::KwUntil)) {
        StmtPtr wait = MakeStmt(StmtKind::Wait, token);
        wait->value = std::move(ticks);
        Expect(TokenKind::Semicolon, "';' 가");
        return wait;
    }
    StmtPtr stmt = MakeStmt(StmtKind::Expr, token);
    stmt->value = ParseWaitUntil(token, std::move(ticks));
    Expect(TokenKind::Semicolon, "';' 가");
    return stmt;
}

// until 조건. 조건은 가장 낮은 결합력으로 끝까지 읽는다: wait 30 until a && b 의 조건은 a && b 다
ExprPtr Parser::ParseWaitUntil(const Token& wait, ExprPtr ticks) {
    Expect(TokenKind::KwUntil, "until 이");
    ExprPtr expr = MakeExpr(ExprKind::Wait, wait);
    expr->left = std::move(ticks);
    expr->right = ParseExpr(kNone);
    return expr;
}

// watch (조건) { … } else …. 몸통은 반드시 블록이다. else 는 끊겼을 때만 돈다(if 의 else 처럼 문장 하나)
// defer 문장. 본문은 문장 하나다(호출 하나 또는 블록)
StmtPtr Parser::ParseDefer() {
    StmtPtr defer = MakeStmt(StmtKind::Defer, Advance());
    defer->branch = ParseStatement();
    if (failed_) {
        return nullptr;
    }
    return defer;
}

StmtPtr Parser::ParseWatch() {
    StmtPtr watch = MakeStmt(StmtKind::Watch, Advance());
    watch->value = ParseCondition();
    if (failed_) {
        return nullptr;
    }
    if (!Check(TokenKind::LeftBrace)) {
        Fail(Peek(), std::format("watch 몸통 '{{' 가 와야 하는데 {}", Found(Peek())));
        return nullptr;
    }
    watch->branch = ParseBlock();
    if (Match(TokenKind::KwElse)) {
        watch->elseBranch = ParseStatement();
    }
    return watch;
}

// track { … }. 몸통은 반드시 블록이다. 어디에 둘 수 있는지는 컴파일러가 본다
StmtPtr Parser::ParseTrack() {
    StmtPtr track = MakeStmt(StmtKind::Track, Advance());
    if (!Check(TokenKind::LeftBrace)) {
        Fail(Peek(), std::format("track 몸통 '{{' 가 와야 하는데 {}", Found(Peek())));
        return nullptr;
    }
    track->branch = ParseBlock();
    return track;
}

// ( 조건 )
ExprPtr Parser::ParseCondition() {
    Expect(TokenKind::LeftParen, "'(' 가");
    if (failed_) {
        return nullptr;
    }
    ExprPtr condition = ParseExpr(kNone);
    if (failed_) {
        return nullptr;
    }
    Expect(TokenKind::RightParen, "')' 가");
    return condition;
}

// if (c) 문장 [else 문장]. else 는 가장 가까운 if 에 붙는다. else if 는 else 뒤의 문장이 if 인 것일 뿐이다
StmtPtr Parser::ParseIf() {
    StmtPtr stmt = MakeStmt(StmtKind::If, Advance());
    stmt->value = ParseCondition();
    if (failed_) {
        return nullptr;
    }
    stmt->branch = ParseStatement();
    if (Match(TokenKind::KwElse)) {
        stmt->elseBranch = ParseStatement();
    }
    return stmt;
}

StmtPtr Parser::ParseWhile() {
    StmtPtr stmt = MakeStmt(StmtKind::While, Advance());
    stmt->value = ParseCondition();
    if (failed_) {
        return nullptr;
    }
    stmt->branch = ParseStatement();
    return stmt;
}

// for (처음; 조건; 매번끝) 문장. 세 자리 모두 비울 수 있다. 처음은 선언이나 단순 문장, 매번끝은 단순 문장(';' 없이)
StmtPtr Parser::ParseFor() {
    StmtPtr stmt = MakeStmt(StmtKind::For, Advance());
    Expect(TokenKind::LeftParen, "'(' 가");
    if (failed_) {
        return nullptr;
    }
    if (!Match(TokenKind::Semicolon)) {
        bool declaration = IsValueTypeKeyword(Peek().kind) || Check(TokenKind::KwVar) || Check(TokenKind::KwVoid) ||
                           StartsUserTypeDeclaration();
        stmt->init = declaration ? ParseVar() : ParseSimpleStatement();
        if (failed_) {
            return nullptr;
        }
    }
    if (!Check(TokenKind::Semicolon)) {
        stmt->value = ParseExpr(kNone);
        if (failed_) {
            return nullptr;
        }
    }
    Expect(TokenKind::Semicolon, "';' 가");
    if (failed_) {
        return nullptr;
    }
    if (!Check(TokenKind::RightParen)) {
        stmt->step = ParseSimpleStatement(false);
        if (failed_) {
            return nullptr;
        }
    }
    Expect(TokenKind::RightParen, "')' 가");
    if (failed_) {
        return nullptr;
    }
    stmt->branch = ParseStatement();
    return stmt;
}

// switch (값) { case 상수: ... default: ... }
StmtPtr Parser::ParseSwitch() {
    StmtPtr sw = MakeStmt(StmtKind::Switch, Advance());
    Expect(TokenKind::LeftParen, "'(' 가");
    sw->value = ParseExpr(kNone);
    Expect(TokenKind::RightParen, "')' 가");
    Expect(TokenKind::LeftBrace, "'{' 가");
    while (!Check(TokenKind::RightBrace) && !AtEnd()) {
        if (!Check(TokenKind::KwCase) && !Check(TokenKind::KwDefault)) {
            Fail(Peek(), "switch 안에는 case 또는 default 만 둘 수 있다");
            return nullptr;
        }
        StmtPtr section = MakeStmt(StmtKind::Case, Peek());
        while (Check(TokenKind::KwCase) || Check(TokenKind::KwDefault)) {
            if (Match(TokenKind::KwCase)) {
                section->cases.push_back(ParseExpr(kNone));
                Expect(TokenKind::Colon, "':' 가");
            } else {
                Advance();  // default
                Expect(TokenKind::Colon, "':' 가");
                section->cases.push_back(nullptr);
            }
        }
        while (!Check(TokenKind::KwCase) && !Check(TokenKind::KwDefault) &&
               !Check(TokenKind::RightBrace) && !AtEnd()) {
            if (StmtPtr stmt = Statement()) {
                section->body.push_back(std::move(stmt));
            }
        }
        sw->body.push_back(std::move(section));
    }
    Expect(TokenKind::RightBrace, "'}' 가");
    return sw;
}

StmtPtr Parser::ParseJump() {
    const Token& keyword = Advance();
    StmtPtr stmt = MakeStmt(keyword.kind == TokenKind::KwBreak ? StmtKind::Break : StmtKind::Continue, keyword);
    Expect(TokenKind::Semicolon, "';' 가");
    return stmt;
}

// 식으로 시작하는 문장. 식을 먼저 읽고, 뒤에 대입 연산자나 ++·-- 가 오면 그 식을 대상으로 삼는다.
// for 의 매번끝 자리는 ';' 없이 끝난다(needSemicolon = false)
StmtPtr Parser::ParseSimpleStatement(bool needSemicolon) {
    ExprPtr expr = ParseExpr(kNone);
    if (failed_ || !expr) {
        return nullptr;
    }
    StmtPtr stmt;
    if (IsAssignOperator(Peek().kind)) {
        stmt = MakeStmt(StmtKind::Assign, Advance());
        RequireAssignable(*expr);
        stmt->target = std::move(expr);
        stmt->value = ParseExpr(kNone);
    } else if (Check(TokenKind::PlusPlus) || Check(TokenKind::MinusMinus)) {
        stmt = MakeStmt(StmtKind::Increment, Advance());
        RequireAssignable(*expr);
        stmt->target = std::move(expr);
    } else {
        stmt = MakeStmt(StmtKind::Expr, expr->token);
        stmt->value = std::move(expr);
    }
    if (needSemicolon) {
        Expect(TokenKind::Semicolon, "';' 가");
    }
    return stmt;
}

// 지금은 이름에만 대입한다. 멤버(obj.x)·첨자(a[i])는 그것들을 컴파일하는 단계에서 더한다
void Parser::RequireAssignable(const Expr& target) {
    if (target.kind != ExprKind::Name) {
        Fail(target.token, "대입할 수 없는 대상이다");
        return;
    }
}

// Pratt 파서의 심장. 앞에 오는 것(전위)을 하나 읽고, 뒤에 오는 연산자가 minPrecedence 보다
// 단단히 붙는 동안 그 연산자로 왼쪽 식을 키워 나간다
ExprPtr Parser::ParseExpr(int minPrecedence) {
    DepthGuard depth(*this);
    if (!depth.ok) {
        Fail(Peek(), std::format("문장과 식이 너무 깊게 겹쳤다({}단을 넘는다)", kMaxParseDepth));
        return nullptr;
    }
    ExprPtr left = ParsePrefix();
    if (failed_ || !left) {
        return nullptr;
    }
    while (!failed_) {
        int precedence = InfixPrecedence(Peek().kind);
        if (precedence <= minPrecedence) {
            return left;
        }
        const Token& op = Advance();
        left = ParseInfix(std::move(left), op, precedence);
        if (failed_ || !left) {
            return nullptr;
        }
    }
    return nullptr;
}

// 식의 첫 토큰으로 할 수 있는 것: 리터럴, 이름, 괄호, 단항 연산자
ExprPtr Parser::ParsePrefix() {
    const Token& token = Peek();
    switch (token.kind) {
        case TokenKind::Int:
        case TokenKind::Float:
        case TokenKind::Seconds:
        case TokenKind::String:
            Advance();
            return ParseLiteral(token);
        case TokenKind::KwTrue: Advance(); return MakeExpr(ExprKind::True, token);
        case TokenKind::KwFalse: Advance(); return MakeExpr(ExprKind::False, token);
        case TokenKind::KwNil: Advance(); return MakeExpr(ExprKind::Nil, token);
        case TokenKind::KwSelf: Advance(); return MakeExpr(ExprKind::Self, token);
        case TokenKind::KwState: {
            Advance();
            if (!Check(TokenKind::EqualEqual) && !Check(TokenKind::BangEqual)) {
                Fail(Peek(), "state 뒤에는 == 또는 != 가 와야 한다");
                return nullptr;
            }
            bool isEqual = Advance().kind == TokenKind::EqualEqual;
            Token name = Expect(TokenKind::Identifier, "상태 이름이 있어야 한다");
            ExprPtr expr = MakeExpr(ExprKind::IsState, name);
            expr->intValue = isEqual ? 1 : 0;
            return expr;
        }
        case TokenKind::KwVec2:
        case TokenKind::KwVec3:
        case TokenKind::KwVec4:
        case TokenKind::KwQuat:
        case TokenKind::KwColor: {
            Advance();
            Expect(TokenKind::LeftParen, "'(' 가");
            if (failed_) {
                return nullptr;
            }
            ExprPtr vec = MakeExpr(ExprKind::Construct, token);
            if (!Check(TokenKind::RightParen)) {
                do {
                    vec->args.push_back(ParseExpr(kNone));
                } while (!failed_ && Match(TokenKind::Comma));
            }
            if (failed_) {
                return nullptr;
            }
            Expect(TokenKind::RightParen, "')' 가");
            return vec;
        }
        case TokenKind::Identifier: Advance(); return MakeExpr(ExprKind::Name, token);
        case TokenKind::LeftParen: {
            // 괄호는 노드를 만들지 않는다. 안쪽을 처음부터(최저 결합력으로) 읽을 뿐이다
            Advance();
            ExprPtr inner = ParseExpr(kNone);
            Expect(TokenKind::RightParen, "')' 가");
            return inner;
        }
        case TokenKind::KwWait: {
            // 식 안의 wait 는 until 이 있어야 한다(값이 그것이다). bool ok = wait 30 until Near;
            Advance();
            ExprPtr ticks;
            if (!Check(TokenKind::KwUntil)) {
                ticks = ParseExpr(kNone);
            }
            return ParseWaitUntil(token, std::move(ticks));
        }
        case TokenKind::Minus:
        case TokenKind::Bang: {
            Advance();
            ExprPtr expr = MakeExpr(ExprKind::Unary, token);
            // 단항보다 약한 것(이항 연산자)은 피연산자에 넣지 않는다. 후위는 더 강하니 들어간다: -a.b 는 -(a.b)
            expr->left = ParseExpr(kUnary);
            return expr;
        }
        default:
            Fail(token, std::format("식이 와야 하는데 {}", Found(token)));
            return nullptr;
    }
}

// 왼쪽 식 뒤에 연산자가 왔다. 오른쪽을 얼마나 멀리 읽을지가 결합 방향을 정한다
ExprPtr Parser::ParseInfix(ExprPtr left, const Token& op, int precedence) {
    switch (op.kind) {
        case TokenKind::LeftParen: {
            ExprPtr call = MakeExpr(ExprKind::Call, op);
            call->left = std::move(left);
            if (!Check(TokenKind::RightParen)) {
                do {
                    call->args.push_back(ParseExpr(kNone));
                } while (Match(TokenKind::Comma));
            }
            Expect(TokenKind::RightParen, "')' 가");
            return call;
        }
        case TokenKind::Dot: {
            const Token& name = Expect(TokenKind::Identifier, "'.' 뒤에 이름이");
            ExprPtr member = MakeExpr(ExprKind::Member, name);
            member->left = std::move(left);
            return member;
        }
        case TokenKind::LeftBracket: {
            ExprPtr index = MakeExpr(ExprKind::Index, op);
            index->left = std::move(left);
            index->right = ParseExpr(kNone);
            Expect(TokenKind::RightBracket, "']' 가");
            return index;
        }
        case TokenKind::Question: {
            // 가운데는 괄호처럼 ':' 까지 무엇이든. 거짓 쪽은 결합력을 하나 낮춰 읽어 오른쪽 결합이 된다:
            // a ? b : c ? d : e 는 a ? b : (c ? d : e)
            ExprPtr ternary = MakeExpr(ExprKind::Ternary, op);
            ternary->left = std::move(left);
            ternary->right = ParseExpr(kNone);
            Expect(TokenKind::Colon, "':' 가");
            ternary->third = ParseExpr(precedence - 1);
            return ternary;
        }
        default: {
            // 이항 연산자는 왼쪽 결합이다. 오른쪽을 같은 결합력으로 읽으면 같은 연산자를 만나 멈춘다:
            // 1 - 2 - 3 은 (1 - 2) - 3
            ExprPtr binary = MakeExpr(ExprKind::Binary, op);
            binary->left = std::move(left);
            binary->right = ParseExpr(precedence);
            return binary;
        }
    }
}

// 렉서가 남겨 둔 해석을 여기서 한다: 숫자의 값, 문자열의 이스케이프
ExprPtr Parser::ParseLiteral(const Token& token) {
    std::string_view text = token.text;
    switch (token.kind) {
        case TokenKind::Int: {
            ExprPtr expr = MakeExpr(ExprKind::Int, token);
            auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), expr->intValue);
            if (error != std::errc{} || end != text.data() + text.size()) {
                Fail(token, "정수가 너무 크다");
                return nullptr;
            }
            return expr;
        }
        case TokenKind::Float:
        case TokenKind::Seconds: {
            bool seconds = token.kind == TokenKind::Seconds;
            if (seconds) {
                text.remove_suffix(1);
            }
            ExprPtr expr = MakeExpr(seconds ? ExprKind::Seconds : ExprKind::Float, token);
#if defined(__ANDROID__)
            std::string buf(text);
            char* end = nullptr;
            errno = 0;
            expr->floatValue = std::strtod(buf.c_str(), &end);
            if (errno == ERANGE || end != buf.c_str() + buf.size() || !std::isfinite(expr->floatValue)) {
#else
            auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), expr->floatValue);
            if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(expr->floatValue)) {
#endif
                Fail(token, seconds ? "초 리터럴이 너무 크다" : "실수가 너무 크다");
                return nullptr;
            }
            return expr;
        }
        default: {
            // 렉서가 이스케이프가 맞는 것을 이미 확인했다
            ExprPtr expr = MakeExpr(ExprKind::String, token);
            std::string_view body = text.substr(1, text.size() - 2);
            for (size_t i = 0; i < body.size(); i++) {
                char c = body[i];
                if (c == '\\') {
                    char escaped = body[++i];
                    c = escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped;
                }
                expr->stringValue += c;
            }
            return expr;
        }
    }
}

// { e1, e2, ... } 또는 { f1 = e1, f2 = e2, ... }
ExprPtr Parser::ParseRecordInit() {
    const Token& open = Expect(TokenKind::LeftBrace, "'{' 가");
    ExprPtr init = MakeExpr(ExprKind::RecordInit, open);
    if (!Check(TokenKind::RightBrace)) {
        bool named = Peek().kind == TokenKind::Identifier && Peek(1).kind == TokenKind::Equal;
        do {
            if (Check(TokenKind::RightBrace)) {
                break;
            }
            bool itemNamed = Peek().kind == TokenKind::Identifier && Peek(1).kind == TokenKind::Equal;
            if (itemNamed != named) {
                Fail(Peek(), "위치 초기화와 이름 지정 초기화를 섞을 수 없다");
                break;
            }
            if (named) {
                init->fieldNames.push_back(Advance());
                Advance();  // '='
            }
            init->args.push_back(ParseExpr(kNone));
            if (failed_) {
                break;
            }
        } while (Match(TokenKind::Comma));
    }
    Expect(TokenKind::RightBrace, "'}' 가");  // 실패하면 부른 쪽(ParseConst)이 배열 전체를 버린다
    return init;
}

}  // namespace loom
