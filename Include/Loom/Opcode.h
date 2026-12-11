#pragma once

#include "Loom/Api.h"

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
    None,  // 피연산자 없음
    A,     // r
    AB,    // r r  (LOADBOOL 은 B 가 값)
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
    X(AddI, "ADDI", ABC)         /* R[A] = R[B] + R[C]   정수끼리 */                           \
    X(SubI, "SUBI", ABC)         /* R[A] = R[B] - R[C] */                                      \
    X(MulI, "MULI", ABC)         /* R[A] = R[B] * R[C] */                                      \
    X(DivI, "DIVI", ABC)         /* R[A] = R[B] / R[C]   0 으로 나누면 오류 */                 \
    X(ModI, "MODI", ABC)         /* R[A] = R[B] % R[C]   0 으로 나누면 오류 */                 \
    X(AddF, "ADDF", ABC)         /* R[A] = R[B] + R[C]   실수끼리 */                           \
    X(SubF, "SUBF", ABC)         /* R[A] = R[B] - R[C] */                                      \
    X(MulF, "MULF", ABC)         /* R[A] = R[B] * R[C] */                                      \
    X(DivF, "DIVF", ABC)         /* R[A] = R[B] / R[C] */                                      \
    X(ModF, "MODF", ABC)         /* R[A] = R[B] % R[C] */                                      \
    X(NegI, "NEGI", AB)          /* R[A] = -R[B]   정수 */                                     \
    X(NegF, "NEGF", AB)          /* R[A] = -R[B]   실수 */                                     \
    X(Not, "NOT", AB)            /* R[A] = !R[B] */                                            \
    X(Eq, "EQ", ABC)             /* R[A] = R[B] == R[C]   종류 표시를 보고 비교한다 */          \
    X(Ne, "NE", ABC)             /* R[A] = R[B] != R[C] */                                     \
    X(LtI, "LTI", ABC)           /* R[A] = R[B] < R[C]    정수끼리 */                          \
    X(LeI, "LEI", ABC)           /* R[A] = R[B] <= R[C] */                                     \
    X(LtF, "LTF", ABC)           /* R[A] = R[B] < R[C]    실수끼리 */                          \
    X(LeF, "LEF", ABC)           /* R[A] = R[B] <= R[C] */                                     \
    X(Jmp, "JMP", sBx)           /* pc += sBx */                                               \
    X(JmpF, "JMPF", AsBx)        /* R[A] 가 false 면 pc += sBx. bool 이 아니면 오류 */         \
    X(JmpT, "JMPT", AsBx)        /* R[A] 가 true 면 pc += sBx. bool 이 아니면 오류 */          \
    X(Call, "CALL", ABx)         /* 함수 Bx 를 부른다. 인자는 R[A] 부터, 결과는 R[A] 에 */      \
    X(Track, "TRACK", ABx)       /* 함수 Bx 를 새 트랙으로 띄운다. R[0..A-1] 을 그 트랙의 r0.. 에 복사한다 */ \
    X(Join, "JOIN", None)        /* 이 트랙이 띄운 트랙이 모두 끝날 때까지 멈춘다 */          \
    X(GetF, "GETF", AB)          /* R[A] = 필드 B   (이 트랙의 스크립트 인스턴스) */            \
    X(SetF, "SETF", AB)          /* 필드 A = R[B] */                                           \
    X(Go, "GO", ABx)             /* 상태 Bx 로 간다. 인스턴스의 트랙을 끊고 exit → enter */      \
    X(Emit, "EMIT", ABx)         /* 시그널 Bx 를 켠다. 상태를 나갈 때까지 켜진 채다 */          \
    X(WaitSignal, "WAITS", ABx)  /* 시그널 Bx 가 켜질 때까지 멈춘다. 켜져 있으면 바로 지나간다 */ \
    X(Watch, "WATCH", ABx)       /* 조건 함수 Bx 로 watch 를 건다(지역 변수 A 개를 넘긴다). 다음 명령은 끊겼을 때 갈 곳의 JMP */ \
    X(Unwatch, "UNWATCH", None)  /* 마지막에 건 watch 를 푼다 */                               \
    X(Wait, "WAIT", A)           /* R[A] 틱 동안 트랙을 멈춘다. 0 이하면 멈추지 않는다 */      \
    X(ToFloat, "TOFLOAT", AB)    /* R[A] = R[B] 를 실수로. int 를 float 자리에 넣을 때 */      \
    X(CallHost, "CALLHOST", ABx) /* 고정 인자 호스트 함수 Bx 를 부른다. 인자는 R[A] 부터, 결과는 R[A] 에 */ \
    X(CallHostV, "CALLHOSTV", ABx) /* 가변 인자 호스트 함수 Bx 를 부른다. 다음 워드에 인자 수 */ \
    X(MakeVec2, "MAKEVEC2", ABC)   /* R[A] = vec2(float(R[B]), float(R[C])) */                   \
    X(MakeVec3, "MAKEVEC3", AB)    /* R[A] = vec3(R[B], R[B+1], R[B+2]) */                       \
    X(MakeVec4, "MAKEVEC4", AB)    /* R[A] = vec4(R[B], R[B+1], R[B+2], R[B+3]) */               \
    X(MakeQuat, "MAKEQUAT", AB)    /* R[A] = quat(R[B], R[B+1], R[B+2], R[B+3]) */               \
    X(MakeColor, "MAKECOLOR", AB)  /* R[A] = color(R[B], R[B+1], R[B+2], R[B+3]) */              \
    X(GetX, "GETX", AB)            /* R[A] = R[B].x 또는 .r (float) */                           \
    X(GetY, "GETY", AB)            /* R[A] = R[B].y 또는 .g (float) */                           \
    X(GetZ, "GETZ", AB)            /* R[A] = R[B].z 또는 .b (float) */                           \
    X(GetW, "GETW", AB)            /* R[A] = R[B].w 또는 .a (float) */                           \
    X(AddV, "ADDV", ABC)           /* R[A] = R[B] + R[C]   vec2·vec3·vec4·color */               \
    X(SubV, "SUBV", ABC)           /* R[A] = R[B] - R[C] */                                      \
    X(MulVS, "MULVS", ABC)         /* R[A] = R[B] * float(R[C]) */                               \
    X(DivVS, "DIVVS", ABC)         /* R[A] = R[B] / float(R[C]) */                               \
    X(MulV, "MULV", ABC)           /* R[A] = R[B] * R[C]   color*color, quat*quat, quat*vec3 */  \
    X(NegV, "NEGV", AB)            /* R[A] = -R[B]   vec2·vec3·vec4·quat */                      \
    X(Concat, "CONCAT", ABC)       /* R[A] = R[B] + R[C]   문자열 잇기 */                          \
    X(Self, "SELF", A)           /* R[A] = 현재 스크립트 인스턴스 핸들 */                      \
    X(IsState, "ISSTATE", ABx)   /* R[A] = (현재 상태 == Bx) */                                \
    X(LoadElem, "LOADELEM", ABx) /* R[A] = Module::arrays[Bx][R[A]] */                         \
    X(CheckBounds, "CHECKBOUNDS", ABx) /* R[A] 가 0 <= idx < Bx 인지 검사 */                     \
    X(Index, "INDEX", ABC)       /* R[A] = Module::arrays[R[B]][R[C]]   표 참조의 요소. 범위를 넘으면 오류 */ \
    X(Len, "LEN", AB)            /* R[A] = Module::arrays[R[B]] 의 길이   표 참조의 길이 */      \
    X(Return, "RETURN", A)       /* R[A] 를 돌려주고 끝낸다. 이 함수에서 건 defer 를 먼저 돌린다 */             \
    X(Defer, "DEFER", ABx)       /* defer 함수 Bx 를 건다(지역 변수 A 개를 넘긴다). 블록을 나갈 때·트랙이 끊길 때 돈다 */ \
    X(Undefer, "UNDEFER", A)     /* 마지막에 건 defer A 개를 안쪽 것부터 풀며 돌린다(블록 끝, break·continue) */

enum class Op : uint8_t {
#define LOOM_OP_ENTRY(name, text, format) name,
    LOOM_OPCODES(LOOM_OP_ENTRY)
#undef LOOM_OP_ENTRY
};

constexpr int kMaxRegisters = 256;
// 함수 하나 안에서 겹칠 수 있는 watch 몸통 수. 컴파일러와 역직렬화 검증이 함께 지킨다(검증의 흐름 분석이 명령마다 이만큼의 표시를 든다)
constexpr int kMaxWatchNesting = 64;
constexpr int kMaxConstants = 65536;
constexpr int kMaxHostFunctions = 65536;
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

LOOM_API const char* OpName(Op op);
LOOM_API OpFormat OpFormatOf(Op op);

}  // namespace loom
