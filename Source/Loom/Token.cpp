#include "Loom/Token.h"

namespace loom {

// 진단 메시지와 디버그 출력용 토큰 이름 변환 테이블
const char* TokenKindName(TokenKind kind) {
    switch (kind) {
#define LOOM_NAME_ENTRY(name) \
    case TokenKind::name:     \
        return #name;
        LOOM_TOKEN_KINDS(LOOM_NAME_ENTRY)
#undef LOOM_NAME_ENTRY
    }
    return "?";
}

}  // namespace loom
