#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

// 연산 규칙(Docs/vm.md "연산 규칙")은 여기 한 곳에만 있다. VM 의 타입별 명령과 컴파일러의 상수 접기가 같이 쓴다.
// 두 곳에 따로 적으면 언젠가 어긋나고, 그러면 접은 결과와 실행한 결과가 달라진다.
// 피연산자 타입이 명령에 맞는지는 컴파일러가 보장한다(정적 타입). 여기서는 값만 계산한다

// 정수. 넘침은 C# 처럼 감싼다(가장 큰 정수 + 1 은 가장 작은 정수)
int64_t IntAdd(int64_t a, int64_t b);
int64_t IntSub(int64_t a, int64_t b);
int64_t IntMul(int64_t a, int64_t b);
int64_t IntNeg(int64_t a);

// 0 쪽으로 자른다(-7 / 2 는 -3). 나머지의 부호는 나뉘는 수를 따른다(-7 % 3 은 -1). 0 으로 나누면 오류 메시지를 돌려준다
std::optional<std::string> IntDiv(int64_t a, int64_t b, int64_t& out);
std::optional<std::string> IntMod(int64_t a, int64_t b, int64_t& out);

// 실수 나머지. 나머지 실수 연산은 C++ 연산자 그대로다(IEEE 754: 0 으로 나누면 inf)
double FloatMod(double a, double b);

// 쿼터니언 곱(해밀턴 곱)과 3차원 벡터 회전
Quat QuatMul(const Quat& a, const Quat& b);
Vec3 QuatRotate(const Quat& q, const Vec3& v);

// 타입별 명령 하나를 값으로 계산한다. 상수 접기가 쓴다(VM 은 명령마다 위 함수를 바로 부른다).
// 이항: ADDI…MODI, ADDF…MODF, LTI LEI LTF LEF, EQ NE. 단항: NEGI NEGF NOT. 실패하면 오류 메시지를 돌려준다
std::optional<std::string> EvaluateBinary(Op op, const Value& a, const Value& b, Value& out);
std::optional<std::string> EvaluateUnary(Op op, const Value& v, Value& out);

}  // namespace loom
