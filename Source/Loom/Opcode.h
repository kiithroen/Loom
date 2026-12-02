#pragma once

#include <cstdint>

namespace loom {

// 명령 하나는 32비트다.
//
//   31      24 23      16 15       8 7        0
//  +----------+----------+----------+----------+
//  |    C     |    B     |    A     |  opcode  |   ABC 형식
//  +----------+----------+----------+----------+
//  |         Bx          |    A     |  opcode  |   ABx 형식(Bx 는 16비트)
//  +---------------------+----------+----------+
//
// A·B·C 는 레지스터 번호(0~255)이고, Bx 는 상수 번호(0~65535)다.
// 점프는 Bx 자리에 부호 있는 거리 sBx 를 둔다. 음수를 넣으려고 kJumpBias 를 더해 저장한다(sBx = Bx - kJumpBias)
using Instruction = uint32_t;

enum class OpFormat {
    A,     // r
    AB,    // r r  (LOADBOOL·CHECK 는 B 가 값·타입)
    ABC,   // r r r  (CALLHOST 는 B 가 인자 수, C 가 호스트 함수 번호)
    ABx,   // r k
    AsBx,  // r 거리
    sBx,   // 거리
};

// 명령 목록(X-매크로). 이름, 디스어셈블러 철자, 피연산자 형식을 한 곳에 적는다
#define LOOM_OPCODES(X)                                                                        \
    X(Move, "MOVE", AB)          /* R[A] = R[B] */                                             \
    X(LoadK, "LOADK", ABx)       /* R[A] = K[Bx] */                                            \
    X(LoadNil, "LOADNIL", A)     /* R[A] = nil */                                              \
    X(LoadBool, "LOADBOOL", AB)  /* R[A] = (B != 0) */                                         \
    X(Add, "ADD", ABC)           /* R[A] = R[B] + R[C] */                                      \
    X(Sub, "SUB", ABC)           /* R[A] = R[B] - R[C] */                                      \
    X(Mul, "MUL", ABC)           /* R[A] = R[B] * R[C] */                                      \
    X(Div, "DIV", ABC)           /* R[A] = R[B] / R[C] */                                      \
    X(Mod, "MOD", ABC)           /* R[A] = R[B] % R[C] */                                      \
    X(Neg, "NEG", AB)            /* R[A] = -R[B] */                                            \
    X(Not, "NOT", AB)            /* R[A] = !R[B] */                                            \
    X(Eq, "EQ", ABC)             /* R[A] = R[B] == R[C] */                                     \
    X(Ne, "NE", ABC)             /* R[A] = R[B] != R[C] */                                     \
    X(Lt, "LT", ABC)             /* R[A] = R[B] < R[C] */                                      \
    X(Le, "LE", ABC)             /* R[A] = R[B] <= R[C] */                                     \
    X(Jmp, "JMP", sBx)           /* pc += sBx */                                               \
    X(JmpF, "JMPF", AsBx)        /* R[A] 가 false 면 pc += sBx. bool 이 아니면 오류 */         \
    X(JmpT, "JMPT", AsBx)        /* R[A] 가 true 면 pc += sBx. bool 이 아니면 오류 */          \
    X(Call, "CALL", ABx)         /* 함수 Bx 를 부른다. 인자는 R[A] 부터, 결과는 R[A] 에 */      \
    X(Check, "CHECK", AB)        /* R[A] 가 타입 B 인가. int 를 float 자리에 넣으면 바꾼다 */ \
    X(CallHost, "CALLHOST", ABC) /* 호스트 함수 C 를 부른다. 인자 B 개는 R[A] 부터, 결과는 R[A] 에 */ \
    X(Return, "RETURN", A)       /* R[A] 를 돌려주고 끝낸다 */

enum class Op : uint8_t {
#define LOOM_OP_ENTRY(name, text, format) name,
    LOOM_OPCODES(LOOM_OP_ENTRY)
#undef LOOM_OP_ENTRY
};

constexpr int kMaxRegisters = 256;
constexpr int kMaxConstants = 65536;
constexpr int kJumpBias = 32767;  // sBx 는 -32767 ~ 32768

constexpr Instruction EncodeABC(Op op, int a, int b, int c) {
    return static_cast<uint32_t>(op) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(b) << 16 |
           static_cast<uint32_t>(c) << 24;
}
constexpr Instruction EncodeABx(Op op, int a, int bx) {
    return static_cast<uint32_t>(op) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(bx) << 16;
}
constexpr Instruction EncodeAsBx(Op op, int a, int sbx) { return EncodeABx(op, a, sbx + kJumpBias); }

constexpr Op GetOp(Instruction i) { return static_cast<Op>(i & 0xFF); }
constexpr int GetA(Instruction i) { return (i >> 8) & 0xFF; }
constexpr int GetB(Instruction i) { return (i >> 16) & 0xFF; }
constexpr int GetC(Instruction i) { return (i >> 24) & 0xFF; }
constexpr int GetBx(Instruction i) { return (i >> 16) & 0xFFFF; }
constexpr int GetSBx(Instruction i) { return GetBx(i) - kJumpBias; }

const char* OpName(Op op);
OpFormat OpFormatOf(Op op);

}  // namespace loom
