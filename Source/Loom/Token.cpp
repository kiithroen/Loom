#include "Loom/Token.h"

namespace loom {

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
