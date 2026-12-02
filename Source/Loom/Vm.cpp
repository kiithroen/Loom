#include "Loom/Vm.h"

#include <format>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "Loom/Operations.h"

namespace loom {
namespace {

// 부르는 중인 함수 하나. 레지스터는 값 스택의 base 부터 maxRegisters 칸이다(레지스터 창)
struct Frame {
    const Proto* proto;
    size_t pc;    // 다음에 꺼낼 명령. 다른 함수를 부르는 동안 여기 맡겨 둔다
    size_t base;  // 이 함수의 r0 이 값 스택의 몇 번째 칸인가
};

}  // namespace

RunResult Execute(const Module& module, const Host& host, StringPool& strings) {
    // CALLHOST 는 번호로 부르니 컴파일한 호스트와 다른 호스트로 돌리면 엉뚱한 함수를 부른다
    bool sameHost = module.hostNames.size() == host.Size();
    for (size_t i = 0; sameHost && i < host.Size(); i++) {
        sameHost = module.hostNames[i] == host.At(static_cast<int>(i)).name;
    }
    if (!sameHost) {
        throw std::invalid_argument("컴파일할 때와 다른 호스트로 돌리려 한다");
    }

    // 모든 함수의 레지스터가 이 배열 하나에 산다. 부를 때마다 위에 창을 하나 더 연다
    std::vector<Value> stack;
    std::vector<Frame> frames;

    // 지금 함수의 것을 지역 변수에 꺼내 둔다. 부르기·돌아오기로 함수가 바뀌거나 스택이 커지면(포인터가 바뀐다) 다시 꺼낸다
    const Proto* proto = nullptr;
    const Instruction* code = nullptr;
    const Value* K = nullptr;
    Value* R = nullptr;
    size_t pc = 0;
    auto load = [&] {
        Frame& frame = frames.back();
        proto = frame.proto;
        code = proto->code.data();
        K = proto->constants.data();
        R = stack.data() + frame.base;
        pc = frame.pc;
    };
    auto enter = [&](const Proto* callee, size_t base) {
        if (stack.size() < base + callee->maxRegisters) {
            stack.resize(base + callee->maxRegisters);
        }
        frames.push_back({callee, 0, base});
    };

    enter(module.functions[0].get(), 0);
    load();

    // 명령 해석 고리. 꺼내고(fetch) → 가르고(decode) → 한다(execute).
    // pc 는 꺼낸 직후 다음 명령을 가리킨다. 점프 거리 sBx 는 그 다음 명령에서부터 잰다
    for (;;) {
        Instruction i = code[pc++];
        Op op = GetOp(i);
        int a = GetA(i);
        std::optional<std::string> error;

        switch (op) {
            case Op::Move: R[a] = R[GetB(i)]; break;
            case Op::LoadK: R[a] = K[GetBx(i)]; break;
            case Op::LoadNil: R[a] = Value::Nil(); break;
            case Op::LoadBool: R[a] = Value::Bool(GetB(i) != 0); break;
            // 타입별 명령은 피연산자의 종류 표시를 보지 않는다. 타입은 컴파일러가 맞췄다(정적 타입).
            // 쓰는 값에는 종류 표시를 붙인다. Any 인자(print)와 EQ·NE 가 그것을 본다.
            // 연산 규칙(넘침, 자르기, 0 으로 나누기)은 Operations.cpp 한 곳에 있고, 컴파일러의 상수 접기도 같은 함수를 쓴다
            case Op::AddI: R[a] = Value::Int(IntAdd(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::SubI: R[a] = Value::Int(IntSub(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::MulI: R[a] = Value::Int(IntMul(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::DivI:
            case Op::ModI: {
                int64_t result = 0;
                auto divide = op == Op::DivI ? IntDiv : IntMod;
                error = divide(R[GetB(i)].integer, R[GetC(i)].integer, result);
                if (!error) {
                    R[a] = Value::Int(result);
                }
                break;
            }
            case Op::AddF: R[a] = Value::Float(R[GetB(i)].number + R[GetC(i)].number); break;
            case Op::SubF: R[a] = Value::Float(R[GetB(i)].number - R[GetC(i)].number); break;
            case Op::MulF: R[a] = Value::Float(R[GetB(i)].number * R[GetC(i)].number); break;
            case Op::DivF: R[a] = Value::Float(R[GetB(i)].number / R[GetC(i)].number); break;
            case Op::ModF: R[a] = Value::Float(FloatMod(R[GetB(i)].number, R[GetC(i)].number)); break;
            case Op::NegI: R[a] = Value::Int(IntNeg(R[GetB(i)].integer)); break;
            case Op::NegF: R[a] = Value::Float(-R[GetB(i)].number); break;
            case Op::Not: R[a] = Value::Bool(!R[GetB(i)].boolean); break;
            case Op::Eq: R[a] = Value::Bool(ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::Ne: R[a] = Value::Bool(!ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::LtI: R[a] = Value::Bool(R[GetB(i)].integer < R[GetC(i)].integer); break;
            case Op::LeI: R[a] = Value::Bool(R[GetB(i)].integer <= R[GetC(i)].integer); break;
            case Op::LtF: R[a] = Value::Bool(R[GetB(i)].number < R[GetC(i)].number); break;
            case Op::LeF: R[a] = Value::Bool(R[GetB(i)].number <= R[GetC(i)].number); break;
            case Op::Jmp: pc += GetSBx(i); break;
            // 조건이 bool 인 것은 컴파일러가 보장한다(정적 타입)
            case Op::JmpF:
            case Op::JmpT:
                if (R[a].boolean == (op == Op::JmpT)) {
                    pc += GetSBx(i);
                }
                break;
            case Op::Call: {
                // 인자는 이미 R[A] 부터 놓여 있다. 그 칸을 불린 함수의 r0 으로 삼아 창을 연다. 인자를 옮기지 않는다
                if (frames.size() >= kMaxCallDepth) {
                    error = std::format("호출이 너무 깊다({}단을 넘는다)", kMaxCallDepth);
                    break;
                }
                frames.back().pc = pc;
                enter(module.functions[GetBx(i)].get(), frames.back().base + a);
                load();
                continue;
            }
            // int 를 float 자리(변수·인자·반환값)에 넣을 때 컴파일러가 낸다. R[B] 가 int 인 것도 컴파일러가 보장한다
            case Op::ToFloat: R[a] = Value::Float(static_cast<double>(R[GetB(i)].integer)); break;
            case Op::CallHost: {
                // 인자 B 개가 R[A] 부터 놓여 있다. 복사하지 않고 그 칸들을 그대로 보여 준다. 결과는 R[A] 에 둔다.
                // 호스트 함수는 C++ 함수라 프레임을 쌓지 않는다. 돌아오면 바로 다음 명령이다
                HostCall call{std::span<const Value>(R + a, GetB(i)), Value::Nil(), strings};
                error = host.At(GetC(i)).callback(call);
                if (!error) {
                    R[a] = call.result;
                }
                break;
            }
            case Op::Return: {
                // 결과는 이 함수의 r0 자리(= 부른 쪽의 CALL A)에 둔다. 부른 쪽은 거기서 결과를 읽는다
                Value result = R[a];
                size_t base = frames.back().base;
                frames.pop_back();
                if (frames.empty()) {
                    return {true, result, {}};
                }
                stack[base] = result;
                load();
                continue;
            }
        }

        if (error) {
            const SourcePos& at = proto->positions[pc - 1];
            return {false, {}, {at.line, at.column, *error}};
        }
    }
}

}  // namespace loom
