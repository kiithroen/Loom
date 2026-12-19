#pragma once

#include <string_view>

namespace loom {

// 토큰 종류 목록(X-매크로). enum 과 덤프용 이름 문자열을 이 목록 하나에서 만든다.
// 키워드는 Kw 로 시작하고, 키워드 표(Lexer.cpp)에 철자가 있다
#define LOOM_TOKEN_KINDS(X)                                                                        \
    /* 괄호와 구두점 */                                                                            \
    X(LeftParen) X(RightParen) X(LeftBrace) X(RightBrace) X(LeftBracket) X(RightBracket)           \
    X(Comma) X(Semicolon) X(Colon) X(Dot) X(Question)                                              \
    /* 연산자 */                                                                                   \
    X(Plus) X(Minus) X(Star) X(Slash) X(Percent)                                                   \
    X(Bang) X(BangEqual) X(Equal) X(EqualEqual)                                                    \
    X(Less) X(LessEqual) X(Greater) X(GreaterEqual)                                                \
    X(AndAnd) X(OrOr)                                                                              \
    X(PlusEqual) X(MinusEqual) X(StarEqual) X(SlashEqual) X(PlusPlus) X(MinusMinus)                \
    /* 리터럴과 이름 */                                                                            \
    X(Identifier) X(Int) X(Float) X(Seconds) X(String)                                             \
    /* 키워드: 구조 */                                                                             \
    X(KwNamespace) X(KwPrivate) X(KwPublic) X(KwOverride) X(KwScript) X(KwEnum) X(KwRecord) X(KwState) X(KwInitial) X(KwEnter) X(KwUpdate) X(KwExit) X(KwOn) X(KwIgnore) X(KwTrack) \
    /* 키워드: 흐름과 대기 */                                                                      \
    X(KwSignal) X(KwEmit) X(KwWait) X(KwUntil) X(KwWatch) X(KwDefer) X(KwGo)                                  \
    /* 키워드: 선언과 타입 */                                                                      \
    X(KwConst) X(KwVar) X(KwInt) X(KwFloat) X(KwBool) X(KwString) X(KwObject) X(KwVec2) X(KwVec3) \
    X(KwVec4) X(KwQuat) X(KwColor) X(KwVoid) \
    /* 키워드: 제어문 */                                                                           \
    X(KwIf) X(KwElse) X(KwWhile) X(KwFor) X(KwSwitch) X(KwCase) X(KwDefault) X(KwReturn) X(KwBreak) X(KwContinue) \
    /* 키워드: 값 */                                                                               \
    X(KwTrue) X(KwFalse) X(KwNil) X(KwSelf)                                                        \
    /* 특수 */                                                                                     \
    X(Error) X(Eof)

enum class TokenKind {
#define LOOM_ENUM_ENTRY(name) name,
    LOOM_TOKEN_KINDS(LOOM_ENUM_ENTRY)
#undef LOOM_ENUM_ENTRY
};

// 렉서는 원문을 해석하지 않는다. 숫자의 값, 문자열의 이스케이프는 뒤 단계가 text 를 보고 푼다
struct Token {
    TokenKind kind;
    std::string_view text;  // 원문 조각(문자열은 따옴표까지). Error 면 오류 메시지
    int line;               // 1 부터
    int column;             // 1 부터, 바이트가 아니라 글자(UTF-8 코드 포인트) 단위
    int file = -1;          // Module::files 인덱스. 단일/익명 소스는 -1
};

const char* TokenKindName(TokenKind kind);

}  // namespace loom
