#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Token.h"

namespace loom {

struct Diagnostic {
    int line;
    int column;
    std::string message;
};

// 토큰 배열을 AST 로 만든다. 식은 Pratt 파서로 읽는다(Docs/parser.md).
// 오류가 나면 진단을 남기고 다음 문장 경계(';')까지 건너뛰어 이어 간다
class Parser {
public:
    explicit Parser(std::vector<Token> tokens);

    // "식;" 하나를 읽는다. 오류면 nullptr 이고, 진단을 남긴 뒤 다음 ';' 뒤까지 건너뛴 상태다
    ExprPtr ExpressionStatement();

    bool AtEnd() const;
    const std::vector<Diagnostic>& Diagnostics() const { return diagnostics_; }

private:
    struct ParseError {};  // 오류에서 문장 경계까지 한 번에 빠져나가는 데 쓴다

    std::vector<Token> tokens_;
    size_t current_ = 0;
    std::vector<Diagnostic> diagnostics_;

    const Token& Peek() const { return tokens_[current_]; }
    const Token& Advance();
    bool Check(TokenKind kind) const { return Peek().kind == kind; }
    bool Match(TokenKind kind);
    const Token& Expect(TokenKind kind, std::string_view what);
    [[noreturn]] void Fail(const Token& at, std::string message);
    void Synchronize();

    ExprPtr ParseExpr(int minPrecedence);
    ExprPtr ParsePrefix();
    ExprPtr ParseInfix(ExprPtr left, const Token& op, int precedence);
    ExprPtr ParseLiteral(const Token& token);
};

// loom ast, 골든 테스트용. "식; 식; …" 을 읽어 한 줄에 하나씩 S-식이나 오류를 찍는다
std::string DumpExpressions(std::string_view source, bool* hadError = nullptr);

}  // namespace loom
