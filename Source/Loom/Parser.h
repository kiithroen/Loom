#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Diagnostic.h"
#include "Loom/Token.h"

namespace loom {

// 토큰 배열을 AST 로 만든다. 문장은 재귀 하강으로, 식은 Pratt 파서로 읽는다(Docs/compiler.md "파서").
// 오류가 나면 진단을 남기고 다음 문장 경계까지 건너뛰어 이어 간다
class Parser {
public:
    explicit Parser(std::vector<Token> tokens, std::string file = {});

    // 맨 바깥 문장 하나를 읽는다. 오류면 nullptr 이고, 진단을 남긴 뒤 다음 문장 경계까지 건너뛴 상태다
    StmtPtr TopLevelStatement();

    // 파일 끝까지 읽는다. 오류가 난 문장은 빠진다
    std::vector<StmtPtr> Program();

    bool AtEnd() const;
    const std::vector<Diagnostic>& Diagnostics() const { return diagnostics_; }

private:
    std::vector<Token> tokens_;
    size_t current_ = 0;
    bool atTopLevel_ = false;  // 지금 읽기 시작하는 문장이 맨 바깥 문장인가. 함수 선언은 맨 바깥에만 온다
    bool failed_ = false;
    int depth_ = 0;  // 지금 겹쳐 읽는 문장·식의 수(ParseStatement·ParseExpr 재귀)
    std::string file_;
    std::vector<Diagnostic> diagnostics_;

    // 문장·식이 겹칠 수 있는 깊이. 문장은 ParseStatement, 식은 ParseExpr 를 거쳐서만 재귀하므로 둘에서 센다.
    // 넘으면 오류로 멈춘다. 깊은 입력이 파서와 AST 를 재귀로 도는 뒤 단계의 C++ 호출 스택을 넘기지 않게 한다
    static constexpr int kMaxParseDepth = 200;
    struct DepthGuard {
        Parser& parser;
        bool ok;
        explicit DepthGuard(Parser& p) : parser(p), ok(++p.depth_ <= kMaxParseDepth) {}
        ~DepthGuard() { parser.depth_--; }
        DepthGuard(const DepthGuard&) = delete;
        DepthGuard& operator=(const DepthGuard&) = delete;
    };

    const Token& Peek() const { return tokens_[current_]; }
    const Token& Peek(size_t offset) const {
        return current_ + offset < tokens_.size() ? tokens_[current_ + offset] : tokens_.back();
    }
    const Token& Advance();
    bool Check(TokenKind kind) const { return Peek().kind == kind; }
    bool Match(TokenKind kind);
    const Token& Expect(TokenKind kind, std::string_view what);
    void Fail(const Token& at, std::string message);
    void Report(const Token& at, std::string message);  // 진단만 남기고 복구하지 않는다(오류 자리를 이미 문장 끝까지 먹었을 때)
    void Synchronize();
    void SkipBlock();
    void SkipBlockFrom(size_t open);

    StmtPtr Statement();  // 문장 하나. 오류를 잡아 복구하고 nullptr
    StmtPtr Recover(StmtPtr (Parser::*parse)());  // parse 를 부르고, 오류면 문장 경계까지 건너뛰고 nullptr
    StmtPtr ParseStatement();
    StmtPtr ParseBlock();
    StmtPtr ParseVar(bool topLevel = false);
    StmtPtr ParseVarRest(const Token& type, bool array, const Token& name, const Token& qualifier = {});
    bool MatchArraySuffix(const Token& type);
    bool StartsUserTypeDeclaration(size_t offset = 0) const;  // offset 번째 토큰부터 이름 타입 선언인가
    void ParseTypeRef(Token& outQualifier, Token& outType);
    StmtPtr ParseNamespace(bool topLevel);
    StmtPtr ParseVisibility(bool topLevel);
    bool SkipMisplacedModifier();  // 수식어를 붙일 수 없는 멤버 자리(상태 안·enum·record)의 public·private·override 를 진단하고 건너뛴다
    bool StartsNamedMember() const;
    StmtPtr ParseConst();
    StmtPtr ParseEnum(bool topLevel);
    StmtPtr ParseRecord(bool topLevel);
    StmtPtr ParseScript(bool topLevel);
    StmtPtr ParseScriptMember();
    StmtPtr ParseState();
    StmtPtr ParseHandler();
    StmtPtr ParseGo();
    StmtPtr ParseNamed(StmtKind kind, std::string_view what);
    StmtPtr ParseFunction(const Token& returnType, bool returnsArray, const Token& name, const Token& returnQualifier = {});
    void ParseParams(Stmt& owner);
    StmtPtr ParseReturn();
    StmtPtr ParseWait();
    StmtPtr ParseWatch();
    StmtPtr ParseDefer();
    ExprPtr ParseWaitUntil(const Token& wait, ExprPtr ticks);
    StmtPtr ParseTrack();
    StmtPtr ParseIf();
    StmtPtr ParseWhile();
    StmtPtr ParseFor();
    StmtPtr ParseSwitch();
    StmtPtr ParseJump();
    StmtPtr ParseSimpleStatement(bool needSemicolon = true);
    ExprPtr ParseCondition();
    void RequireAssignable(const Expr& target);

    ExprPtr ParseExpr(int minPrecedence);
    ExprPtr ParsePrefix();
    ExprPtr ParseInfix(ExprPtr left, const Token& op, int precedence);
    ExprPtr ParseLiteral(const Token& token);
    ExprPtr ParseRecordInit();
};

}  // namespace loom
