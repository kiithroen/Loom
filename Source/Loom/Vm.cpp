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
            // 연산 규칙은 Operations.cpp 한 곳에 있다. 컴파일러의 상수 접기도 같은 함수를 부른다
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
            case Op::Mod:
            case Op::Eq:
            case Op::Ne:
            case Op::Lt:
            case Op::Le: error = EvaluateBinary(op, R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::Neg:
            case Op::Not: error = EvaluateUnary(op, R[GetB(i)], R[a]); break;
            case Op::Jmp: pc += GetSBx(i); break;
            case Op::JmpF:
            case Op::JmpT: {
                // 조건은 bool 이어야 한다. 다른 값의 참·거짓을 짐작하지 않는다
                const Value& v = R[a];
                if (v.type != ValueType::Bool) {
                    error = std::format("조건은 bool 이어야 한다(받은 값: {})", TypeName(v.type));
                } else if (v.boolean == (op == Op::JmpT)) {
                    pc += GetSBx(i);
                }
                break;
            }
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
            case Op::Check: {
                // 값이 타입 B 인지 본다(타입을 적은 변수·인자·반환값, && || 의 오른쪽). float 자리에 온 int 는 실수로 바꾼다
                ValueType want = static_cast<ValueType>(GetB(i));
                Value& v = R[a];
                if (want == ValueType::Float && v.type == ValueType::Int) {
                    v = Value::Float(static_cast<double>(v.integer));
                } else if (v.type != want) {
                    error = std::format("타입이 맞지 않는다(기대: {}, 받은 값: {})", TypeName(want), TypeName(v.type));
                }
                break;
            }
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
