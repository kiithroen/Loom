#include "Loom/Parser.h"

#include <charconv>
#include <format>

#include "Loom/Lexer.h"

namespace loom {
namespace {

// 결합력(binding power). 클수록 단단히 붙는다. 표는 Docs/parser.md "우선순위"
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

Parser::Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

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
    if (!Check(kind)) {
        Fail(Peek(), std::format("{} 와야 하는데 {}", what, Found(Peek())));
    }
    return Advance();
}

// 진단을 남기고 문장 경계까지 빠져나간다. 렉서가 만든 Error 토큰에서 걸렸으면 렉서의 메시지를 그대로 쓴다
void Parser::Fail(const Token& at, std::string message) {
    if (at.kind == TokenKind::Error) {
        message = std::string(at.text);
    }
    diagnostics_.push_back({at.line, at.column, std::move(message)});
    throw ParseError{};
}

// 공황 모드 복구: 다음 ';' 를 먹을 때까지(또는 파일 끝까지) 토큰을 버린다.
// 한 오류가 뒤따르는 엉뚱한 오류를 줄줄이 만들지 않게 한다
void Parser::Synchronize() {
    while (!AtEnd()) {
        if (Advance().kind == TokenKind::Semicolon) {
            return;
        }
    }
}

ExprPtr Parser::ExpressionStatement() {
    try {
        ExprPtr expr = ParseExpr(kNone);
        Expect(TokenKind::Semicolon, "';' 가");
        return expr;
    } catch (const ParseError&) {
        Synchronize();
        return nullptr;
    }
}

// Pratt 파서의 심장. 앞에 오는 것(전위)을 하나 읽고, 뒤에 오는 연산자가 minPrecedence 보다
// 단단히 붙는 동안 그 연산자로 왼쪽 식을 키워 나간다
ExprPtr Parser::ParseExpr(int minPrecedence) {
    ExprPtr left = ParsePrefix();
    for (;;) {
        int precedence = InfixPrecedence(Peek().kind);
        if (precedence <= minPrecedence) {
            return left;
        }
        const Token& op = Advance();
        left = ParseInfix(std::move(left), op, precedence);
    }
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
        case TokenKind::Identifier: Advance(); return MakeExpr(ExprKind::Name, token);
        case TokenKind::LeftParen: {
            // 괄호는 노드를 만들지 않는다. 안쪽을 처음부터(최저 결합력으로) 읽을 뿐이다
            Advance();
            ExprPtr inner = ParseExpr(kNone);
            Expect(TokenKind::RightParen, "')' 가");
            return inner;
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
            std::from_chars(text.data(), text.data() + text.size(), expr->floatValue);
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

std::string DumpExpressions(std::string_view source, bool* hadError) {
    Parser parser(Lex(source));
    std::string out;
    size_t reported = 0;
    while (!parser.AtEnd()) {
        ExprPtr expr = parser.ExpressionStatement();
        if (expr) {
            out += ToSExpr(*expr) + "\n";
        }
        const std::vector<Diagnostic>& diagnostics = parser.Diagnostics();
        for (; reported < diagnostics.size(); reported++) {
            const Diagnostic& d = diagnostics[reported];
            out += std::format("오류 {}:{} {}\n", d.line, d.column, d.message);
        }
    }
    if (hadError) {
        *hadError = !parser.Diagnostics().empty();
    }
    return out;
}

}  // namespace loom
