#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Diagnostic.h"
#include "Loom/Token.h"

namespace loom {

// 토큰 배열을 AST 로 만든다. 문장은 재귀 하강으로, 식은 Pratt 파서로 읽는다(Docs/parser.md).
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
    std::string file_;
    std::vector<Diagnostic> diagnostics_;

    const Token& Peek() const { return tokens_[current_]; }
    const Token& Peek(size_t offset) const {
        return current_ + offset < tokens_.size() ? tokens_[current_ + offset] : tokens_.back();
    }
    const Token& Advance();
    bool Check(TokenKind kind) const { return Peek().kind == kind; }
    bool Match(TokenKind kind);
    const Token& Expect(TokenKind kind, std::string_view what);
    void Fail(const Token& at, std::string message);
    void Synchronize();
    void SkipBlock();
    void SkipBlockFrom(size_t open);

    StmtPtr Statement();  // 문장 하나. 오류를 잡아 복구하고 nullptr
    StmtPtr Recover(StmtPtr (Parser::*parse)());  // parse 를 부르고, 오류면 문장 경계까지 건너뛰고 nullptr
    StmtPtr ParseStatement();
    StmtPtr ParseBlock();
    StmtPtr ParseVar(bool topLevel = false);
    StmtPtr ParseVarRest(const Token& type, const Token& name);
    StmtPtr ParseConst();
    StmtPtr ParseEnum(bool topLevel);
    StmtPtr ParseRecord(bool topLevel);
    StmtPtr ParseScript(bool topLevel);
    StmtPtr ParseScriptMember();
    StmtPtr ParseState();
    StmtPtr ParseHandler();
    StmtPtr ParseGo();
    StmtPtr ParseNamed(StmtKind kind, std::string_view what);
    StmtPtr ParseFunction(const Token& returnType, const Token& name);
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
