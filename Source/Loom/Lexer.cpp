#include "Loom/Lexer.h"

#include <format>

namespace loom {
namespace {

struct Keyword {
    std::string_view text;
    TokenKind kind;
};

// 키워드 표. 이름을 다 읽은 뒤 여기서 찾는다(최장 일치 후 분류). 키워드가 수십 개라 선형 탐색으로 충분하다
constexpr Keyword kKeywords[] = {
    {"namespace", TokenKind::KwNamespace}, {"private", TokenKind::KwPrivate}, {"public", TokenKind::KwPublic}, {"override", TokenKind::KwOverride},
    {"script", TokenKind::KwScript},   {"enum", TokenKind::KwEnum},     {"record", TokenKind::KwRecord}, {"state", TokenKind::KwState},   {"initial", TokenKind::KwInitial},
    {"enter", TokenKind::KwEnter},     {"update", TokenKind::KwUpdate}, {"exit", TokenKind::KwExit},
    {"on", TokenKind::KwOn},           {"track", TokenKind::KwTrack},   {"signal", TokenKind::KwSignal}, {"ignore", TokenKind::KwIgnore},
    {"emit", TokenKind::KwEmit},       {"wait", TokenKind::KwWait},     {"until", TokenKind::KwUntil},
    {"watch", TokenKind::KwWatch},     {"defer", TokenKind::KwDefer},   {"go", TokenKind::KwGo},         {"const", TokenKind::KwConst},
    {"var", TokenKind::KwVar},         {"int", TokenKind::KwInt},       {"float", TokenKind::KwFloat},
    {"bool", TokenKind::KwBool},       {"string", TokenKind::KwString}, {"object", TokenKind::KwObject},
    {"vec2", TokenKind::KwVec2},       {"vec3", TokenKind::KwVec3},     {"vec4", TokenKind::KwVec4},
    {"quat", TokenKind::KwQuat},       {"color", TokenKind::KwColor},   {"void", TokenKind::KwVoid},
    {"if", TokenKind::KwIf},           {"else", TokenKind::KwElse},     {"while", TokenKind::KwWhile},
    {"for", TokenKind::KwFor},         {"switch", TokenKind::KwSwitch}, {"case", TokenKind::KwCase},
    {"default", TokenKind::KwDefault}, {"return", TokenKind::KwReturn}, {"break", TokenKind::KwBreak},
    {"continue", TokenKind::KwContinue}, {"true", TokenKind::KwTrue},   {"false", TokenKind::KwFalse},
    {"nil", TokenKind::KwNil},         {"self", TokenKind::KwSelf},
};

bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsIdentStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool IsIdentChar(char c) { return IsIdentStart(c) || IsDigit(c); }

// UTF-8 의 이어지는 바이트(10xxxxxx)인가. 글자 하나의 첫 바이트가 아니다
bool IsContinuationByte(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

class Lexer {
public:
    explicit Lexer(std::string_view source, int file = -1) : src_(source), file_(file) {
        // 윈도우 편집기가 붙이는 UTF-8 BOM 은 건너뛴다
        if (src_.starts_with("\xEF\xBB\xBF")) {
            pos_ = 3;
        }
    }

    std::vector<Token> Run() {
        std::vector<Token> tokens;
        for (;;) {
            Token token = Next();
            tokens.push_back(token);
            if (token.kind == TokenKind::Eof) {
                return tokens;
            }
        }
    }

private:
    std::string_view src_;
    int file_ = -1;
    size_t pos_ = 0;
    int line_ = 1;
    int column_ = 1;

    // 지금 읽는 토큰이 시작한 자리
    size_t start_ = 0;
    int startLine_ = 1;
    int startColumn_ = 1;

    bool AtEnd() const { return pos_ >= src_.size(); }

    // 앞을 들여다보기만 한다. 끝을 넘으면 '\0'
    char Peek(size_t ahead = 0) const { return pos_ + ahead < src_.size() ? src_[pos_ + ahead] : '\0'; }

    // 한 바이트 먹고 줄·열을 센다. 열은 글자의 첫 바이트에서만 는다
    char Advance() {
        char c = src_[pos_++];
        if (c == '\n') {
            line_++;
            column_ = 1;
        } else if (!IsContinuationByte(c)) {
            column_++;
        }
        return c;
    }

    bool Match(char expected) {
        if (Peek() != expected) {
            return false;
        }
        Advance();
        return true;
    }

    void MarkStart() {
        start_ = pos_;
        startLine_ = line_;
        startColumn_ = column_;
    }

    Token Make(TokenKind kind) const { return {kind, src_.substr(start_, pos_ - start_), startLine_, startColumn_, file_}; }
    Token Error(std::string_view message) const { return {TokenKind::Error, message, startLine_, startColumn_, file_}; }

    // 공백과 주석을 건너뛴다. 닫히지 않은 블록 주석이면 그 주석의 시작을 토큰 시작으로 두고 메시지를 돌려준다
    const char* SkipTrivia() {
        for (;;) {
            char c = Peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                Advance();
            } else if (c == '/' && Peek(1) == '/') {
                while (!AtEnd() && Peek() != '\n') {
                    Advance();
                }
            } else if (c == '/' && Peek(1) == '*') {
                MarkStart();
                Advance();
                Advance();
                while (!(Peek() == '*' && Peek(1) == '/')) {
                    if (AtEnd()) {
                        return "닫히지 않은 주석";
                    }
                    Advance();
                }
                Advance();
                Advance();
            } else {
                return nullptr;
            }
        }
    }

    Token Next() {
        if (const char* error = SkipTrivia()) {
            return Error(error);
        }
        MarkStart();
        if (AtEnd()) {
            return Make(TokenKind::Eof);
        }

        char c = Advance();
        if (IsIdentStart(c)) {
            return Name();
        }
        if (IsDigit(c)) {
            return Number();
        }

        using K = TokenKind;
        switch (c) {
            case '(': return Make(K::LeftParen);
            case ')': return Make(K::RightParen);
            case '{': return Make(K::LeftBrace);
            case '}': return Make(K::RightBrace);
            case '[': return Make(K::LeftBracket);
            case ']': return Make(K::RightBracket);
            case ',': return Make(K::Comma);
            case ';': return Make(K::Semicolon);
            case ':': return Make(K::Colon);
            case '.': return Make(K::Dot);
            case '?': return Make(K::Question);
            case '%': return Make(K::Percent);
            // 두 글자 연산자는 둘째 글자까지 보고 긴 쪽을 고른다(최장 일치)
            case '+': return Make(Match('+') ? K::PlusPlus : Match('=') ? K::PlusEqual : K::Plus);
            case '-': return Make(Match('-') ? K::MinusMinus : Match('=') ? K::MinusEqual : K::Minus);
            case '*': return Make(Match('=') ? K::StarEqual : K::Star);
            case '/': return Make(Match('=') ? K::SlashEqual : K::Slash);
            case '!': return Make(Match('=') ? K::BangEqual : K::Bang);
            case '=': return Make(Match('=') ? K::EqualEqual : K::Equal);
            case '<': return Make(Match('=') ? K::LessEqual : K::Less);
            case '>': return Make(Match('=') ? K::GreaterEqual : K::Greater);
            case '&': return Match('&') ? Make(K::AndAnd) : Error("'&' 는 혼자 쓰지 않는다. '&&' 를 쓴다");
            case '|': return Match('|') ? Make(K::OrOr) : Error("'|' 는 혼자 쓰지 않는다. '||' 를 쓴다");
            case '"': return String();
            default: break;
        }

        // 문자열·주석 밖의 한글 같은 글자. 글자 하나를 통째로 먹어 오류 하나로 낸다
        while (!AtEnd() && IsContinuationByte(Peek())) {
            Advance();
        }
        return Error("알 수 없는 문자");
    }

    // 이름을 끝까지 읽고 키워드 표에서 찾는다. 없으면 식별자다
    Token Name() {
        while (IsIdentChar(Peek())) {
            Advance();
        }
        std::string_view text = src_.substr(start_, pos_ - start_);
        for (const Keyword& keyword : kKeywords) {
            if (keyword.text == text) {
                return Make(keyword.kind);
            }
        }
        return Make(TokenKind::Identifier);
    }

    // 42, 1.5, 0.5s. 점 뒤에 숫자가 와야 실수다(그래야 1.x 같은 것이 점 연산으로 남는다).
    // 끝에 s 가 붙고 그 뒤가 이름 글자가 아니면 초 리터럴이다
    Token Number() {
        while (IsDigit(Peek())) {
            Advance();
        }
        TokenKind kind = TokenKind::Int;
        if (Peek() == '.' && IsDigit(Peek(1))) {
            Advance();
            while (IsDigit(Peek())) {
                Advance();
            }
            kind = TokenKind::Float;
        }
        if (Peek() == 's' && !IsIdentChar(Peek(1))) {
            Advance();
            return Make(TokenKind::Seconds);
        }
        if (IsIdentChar(Peek())) {
            while (IsIdentChar(Peek())) {
                Advance();
            }
            return Error("숫자 뒤에 글자가 붙었다");
        }
        return Make(kind);
    }

    // 여는 따옴표는 이미 먹었다. 이스케이프는 맞는지만 보고 풀지 않는다.
    // 오류가 나도 닫는 따옴표(또는 줄 끝)까지 먹어서 뒤 토큰이 꼬이지 않게 한다
    Token String() {
        const char* error = nullptr;
        while (!AtEnd() && Peek() != '"' && Peek() != '\n') {
            if (Peek() == '\\') {
                Advance();
                char escaped = Peek();
                if (escaped != 'n' && escaped != 't' && escaped != '"' && escaped != '\\' && error == nullptr) {
                    error = "알 수 없는 이스케이프";
                }
                if (AtEnd() || escaped == '\n') {
                    break;
                }
            }
            Advance();
        }
        if (Peek() != '"') {
            return Error("닫히지 않은 문자열");
        }
        Advance();
        return error ? Error(error) : Make(TokenKind::String);
    }
};

}  // namespace

std::vector<Token> Lex(std::string_view source, int file) { return Lexer(source, file).Run(); }

bool IsKeyword(std::string_view text) {
    for (const Keyword& keyword : kKeywords) {
        if (keyword.text == text) {
            return true;
        }
    }
    return false;
}

std::string DumpTokens(const std::vector<Token>& tokens) {
    std::string out;
    for (const Token& token : tokens) {
        std::string position = std::format("{}:{}", token.line, token.column);
        out += std::format("{:<7} {:<13} {}\n", position, TokenKindName(token.kind), token.text);
    }
    return out;
}

}  // namespace loom
