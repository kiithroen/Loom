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
// A·B·C 는 레지스터 번호(0~255)이고, Bx 는 상수 번호(0~65535)다
using Instruction = uint32_t;

enum class OpFormat { A, AB, ABC, ABx };

// 명령 목록(X-매크로). 이름, 디스어셈블러 철자, 피연산자 형식을 한 곳에 적는다
#define LOOM_OPCODES(X)                                         \
    X(Move, "MOVE", AB)          /* R[A] = R[B] */              \
    X(LoadK, "LOADK", ABx)       /* R[A] = K[Bx] */             \
    X(LoadNil, "LOADNIL", A)     /* R[A] = nil */               \
    X(LoadBool, "LOADBOOL", AB)  /* R[A] = (B != 0) */          \
    X(Add, "ADD", ABC)           /* R[A] = R[B] + R[C] */       \
    X(Sub, "SUB", ABC)           /* R[A] = R[B] - R[C] */       \
    X(Mul, "MUL", ABC)           /* R[A] = R[B] * R[C] */       \
    X(Div, "DIV", ABC)           /* R[A] = R[B] / R[C] */       \
    X(Mod, "MOD", ABC)           /* R[A] = R[B] % R[C] */       \
    X(Neg, "NEG", AB)            /* R[A] = -R[B] */             \
    X(Not, "NOT", AB)            /* R[A] = !R[B] */             \
    X(Eq, "EQ", ABC)             /* R[A] = R[B] == R[C] */      \
    X(Ne, "NE", ABC)             /* R[A] = R[B] != R[C] */      \
    X(Lt, "LT", ABC)             /* R[A] = R[B] < R[C] */       \
    X(Le, "LE", ABC)             /* R[A] = R[B] <= R[C] */      \
    X(Check, "CHECK", AB)        /* R[A] 가 타입 B 인가. int 를 float 자리에 넣으면 바꾼다 */ \
    X(Print, "PRINT", A)         /* R[A] 를 찍는다. 호스트 함수 단계에서 없앤다 */         \
    X(Return, "RETURN", A)       /* R[A] 를 돌려주고 끝낸다 */

enum class Op : uint8_t {
#define LOOM_OP_ENTRY(name, text, format) name,
    LOOM_OPCODES(LOOM_OP_ENTRY)
#undef LOOM_OP_ENTRY
};

constexpr int kMaxRegisters = 256;
constexpr int kMaxConstants = 65536;

constexpr Instruction EncodeABC(Op op, int a, int b, int c) {
    return static_cast<uint32_t>(op) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(b) << 16 |
           static_cast<uint32_t>(c) << 24;
}
constexpr Instruction EncodeABx(Op op, int a, int bx) {
    return static_cast<uint32_t>(op) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(bx) << 16;
}

constexpr Op GetOp(Instruction i) { return static_cast<Op>(i & 0xFF); }
constexpr int GetA(Instruction i) { return (i >> 8) & 0xFF; }
constexpr int GetB(Instruction i) { return (i >> 16) & 0xFF; }
constexpr int GetC(Instruction i) { return (i >> 24) & 0xFF; }
constexpr int GetBx(Instruction i) { return (i >> 16) & 0xFFFF; }

const char* OpName(Op op);
OpFormat OpFormatOf(Op op);

}  // namespace loom
