#include "Loom/Compiler.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace loom {
namespace {

class ExprCompiler {
public:
    ExprCompiler(StringPool& strings, const CompileOptions& options)
        : strings_(strings), options_(options), proto_(std::make_unique<Proto>()) {}

    CompileResult Run(const Expr& expr) {
        CompileResult result;
        try {
            int target = Allocate(expr.token);
            Compile(expr, target);
            Emit(EncodeABC(Op::Return, target, 0, 0), expr.token);
            result.proto = std::move(proto_);
        } catch (const CompileError&) {
            // 진단은 이미 남겼다
        }
        result.diagnostics = std::move(diagnostics_);
        return result;
    }

private:
    struct CompileError {};

    StringPool& strings_;
    const CompileOptions& options_;
    std::unique_ptr<Proto> proto_;
    std::vector<Diagnostic> diagnostics_;
    int freeRegister_ = 0;  // 다음에 줄 레지스터. 그 아래는 모두 쓰는 중이다

    [[noreturn]] void Fail(const Token& at, std::string message) {
        diagnostics_.push_back({at.line, at.column, std::move(message)});
        throw CompileError{};
    }

    // 레지스터는 스택처럼 준다. 맨 위 하나를 주고, 놓을 때도 맨 위부터 놓는다
    int Allocate(const Token& at) {
        if (freeRegister_ >= kMaxRegisters) {
            Fail(at, "식이 너무 복잡하다(레지스터 256개를 넘는다)");
        }
        int reg = freeRegister_++;
        proto_->maxRegisters = std::max(proto_->maxRegisters, freeRegister_);
        return reg;
    }

    void Free(int reg) {
        // 스택 순서를 어기면 컴파일러 버그다
        if (reg != freeRegister_ - 1) {
            throw std::logic_error("레지스터를 스택 순서대로 놓지 않았다");
        }
        freeRegister_--;
    }

    // 같은 상수는 한 번만 넣는다
    int Constant(const Value& value, const Token& at) {
        std::vector<Value>& constants = proto_->constants;
        for (size_t i = 0; i < constants.size(); i++) {
            if (constants[i].type == value.type && ValuesEqual(constants[i], value)) {
                return static_cast<int>(i);
            }
        }
        if (constants.size() >= kMaxConstants) {
            Fail(at, "상수가 너무 많다(65536개를 넘는다)");
        }
        constants.push_back(value);
        return static_cast<int>(constants.size() - 1);
    }

    void Emit(Instruction instruction, const Token& at) {
        proto_->code.push_back(instruction);
        proto_->positions.push_back({at.line, at.column});
    }

    void LoadConstant(const Value& value, int target, const Token& at) {
        Emit(EncodeABx(Op::LoadK, target, Constant(value, at)), at);
    }

    // 식 e 의 값을 레지스터 target 에 남기는 코드를 낸다. 결과 자리를 부르는 쪽이 정해 준다
    void Compile(const Expr& e, int target) {
        switch (e.kind) {
            case ExprKind::Int: LoadConstant(Value::Int(e.intValue), target, e.token); return;
            case ExprKind::Float: LoadConstant(Value::Float(e.floatValue), target, e.token); return;
            case ExprKind::Seconds: {
                // 초 리터럴은 여기서 틱 정수가 된다. 런타임에는 단위가 없다
                int64_t ticks = std::llround(e.floatValue * options_.tickRate);
                LoadConstant(Value::Int(ticks), target, e.token);
                return;
            }
            case ExprKind::String:
                LoadConstant(Value::String(strings_.Intern(e.stringValue)), target, e.token);
                return;
            case ExprKind::True: Emit(EncodeABC(Op::LoadBool, target, 1, 0), e.token); return;
            case ExprKind::False: Emit(EncodeABC(Op::LoadBool, target, 0, 0), e.token); return;
            case ExprKind::Nil: Emit(EncodeABC(Op::LoadNil, target, 0, 0), e.token); return;
            case ExprKind::Unary: {
                // 피연산자를 결과 자리에 계산하고 그 자리에서 바꾼다. 임시 레지스터가 필요 없다
                Compile(*e.left, target);
                Op op = e.token.kind == TokenKind::Minus ? Op::Neg : Op::Not;
                Emit(EncodeABC(op, target, target, 0), e.token);
                return;
            }
            case ExprKind::Binary: CompileBinary(e, target); return;
            case ExprKind::Name: Fail(e.token, "이름(변수)은 아직 지원하지 않는다");
            case ExprKind::Self: Fail(e.token, "self 는 아직 지원하지 않는다");
            case ExprKind::Ternary: Fail(e.token, "삼항 연산자는 아직 지원하지 않는다");
            case ExprKind::Call: Fail(e.token, "함수 호출은 아직 지원하지 않는다");
            case ExprKind::Member: Fail(e.token, "멤버 접근은 아직 지원하지 않는다");
            case ExprKind::Index: Fail(e.token, "첨자는 아직 지원하지 않는다");
        }
    }

    void CompileBinary(const Expr& e, int target) {
        Op op = Op::Add;
        bool swap = false;  // a > b 는 b < a 로, a >= b 는 b <= a 로 낸다. 명령이 LT·LE 둘뿐이다
        switch (e.token.kind) {
            case TokenKind::Plus: op = Op::Add; break;
            case TokenKind::Minus: op = Op::Sub; break;
            case TokenKind::Star: op = Op::Mul; break;
            case TokenKind::Slash: op = Op::Div; break;
            case TokenKind::Percent: op = Op::Mod; break;
            case TokenKind::EqualEqual: op = Op::Eq; break;
            case TokenKind::BangEqual: op = Op::Ne; break;
            case TokenKind::Less: op = Op::Lt; break;
            case TokenKind::LessEqual: op = Op::Le; break;
            case TokenKind::Greater: op = Op::Lt; swap = true; break;
            case TokenKind::GreaterEqual: op = Op::Le; swap = true; break;
            default: Fail(e.token, std::format("'{}' 는 아직 지원하지 않는다", e.token.text));
        }
        // 왼쪽은 결과 자리에, 오른쪽은 임시 레지스터에 계산한다. 계산 순서는 늘 왼쪽 먼저다(swap 은 명령의 피연산자만 바꾼다)
        Compile(*e.left, target);
        int right = Allocate(e.token);
        Compile(*e.right, right);
        if (swap) {
            Emit(EncodeABC(op, target, right, target), e.token);
        } else {
            Emit(EncodeABC(op, target, target, right), e.token);
        }
        Free(right);
    }
};

}  // namespace

CompileResult CompileExpression(const Expr& expr, StringPool& strings, const CompileOptions& options) {
    return ExprCompiler(strings, options).Run(expr);
}

}  // namespace loom
