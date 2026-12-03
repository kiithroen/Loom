#include "Loom/Opcode.h"

namespace loom {

// 디스어셈블러와 진단 출력에서 사용하는 옵코드 이름·형식 조회 테이블
const char* OpName(Op op) {
    switch (op) {
#define LOOM_OP_NAME(name, text, format) \
    case Op::name:                       \
        return text;
        LOOM_OPCODES(LOOM_OP_NAME)
#undef LOOM_OP_NAME
    }
    return "?";
}

OpFormat OpFormatOf(Op op) {
    switch (op) {
#define LOOM_OP_FORMAT(name, text, format) \
    case Op::name:                         \
        return OpFormat::format;
        LOOM_OPCODES(LOOM_OP_FORMAT)
#undef LOOM_OP_FORMAT
    }
    return OpFormat::A;
}

}  // namespace loom
