// 식 컴파일을 맡는다. 호출 검사·방출, 식의 정적 타입 계산(TypeOf·ComputeType·BinaryType), 식을 레지스터에 내는 코드
#include "Loom/CompilerDetail.h"
#include "Loom/Assert.h"

#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include "Loom/StdLib.h"

namespace loom::detail {

// ---- 호출 ---------------------------------------------------------------------------------------------------

// 부르는 함수를 찾고 인자 수를 맞춰 본다. 지역 변수 이름이면 함수가 아니다
Callee Compiler::CheckedCall(const Expr& call) {
    std::optional<Callee> callee;
    Token name;
    bool hasReceiver = false;
    if (call.left->kind == ExprKind::Name) {
        name = call.left->token;
        if (IsVariable(name.text)) {
            Fail(name, std::format("함수가 아니다: {}", name.text));
            return {};
        }
        callee = FindCallee(name.text);
        if (!callee) {
            Fail(name, std::format("선언하지 않은 함수다: {}", name.text));
            return {};
        }
    } else if (call.left->kind == ExprKind::Member) {
        if (call.left->left->kind == ExprKind::Name && IsVisibleNamespace(call.left->left->token.text)) {
            name = call.left->token;
            const std::string_view ns = call.left->left->token.text;
            const FunctionInfo* fn = LookupFunction(module_, name.text, nullptr, currentFile_, ns);
            if (!fn) {
                Fail(name, std::format("선언하지 않은 함수다: {}.{}", ns, name.text));
                return {};
            }
            callee = Callee{fn->name, false, fn->index, fn->params, false, fn->returns, fn->isVoid, false, false, false, fn};
        } else {
            Type receiver = TypeOf(*call.left->left);
            if (failed_) {
                return {};
            }
            if (receiver != StaticType::Object) {
                Fail(call.token, "호출할 수 없는 대상이다");
                return {};
            }
            name = call.left->token;
            int index = module_.host.IndexOfObjectMember(name.text);
            if (index < 0) {
                Fail(name, std::format("object 에 없는 메서드다: {}", name.text));
                return {};
            }
            const HostFunction& fn = module_.host.At(index);
            Callee c{fn.name, true, index, {}, fn.variadic, StaticType::Nil, !fn.returns, fn.waits, fn.property,
                     true, nullptr, fn.formatParam};
            for (size_t i = 0; i < fn.params.size(); i++) {
                c.params.push_back(HostParamType(module_.host, fn, i));
            }
            if (fn.returns) {
                c.returns = HostReturnType(module_.host, fn);
            }
            callee = std::move(c);
            hasReceiver = true;
        }
    } else {
        Fail(call.token, "호출할 수 없는 대상이다");
        return {};
    }

    size_t count = call.args.size();
    size_t receiverOffset = hasReceiver ? 1 : 0;
    size_t expectedParams = callee->params.size() - receiverOffset;
    if (callee->variadic) {
        size_t fixed = expectedParams - 1;
        if (count < fixed) {
            Fail(call.token, std::format("{} 는 인자를 {}개 이상 받는다(받은 수: {})", name.text, fixed, count));
        }
    } else if (count != expectedParams) {
        Fail(call.token,
             std::format("{} 는 인자를 {}개 받는다(받은 수: {})", name.text, expectedParams, count));
    }
    if (!noSuspend_.empty() && callee->waits) {
        Fail(name, std::format("{} 에서는 멈추는 호스트 함수를 부를 수 없다: {}", noSuspend_, name.text));
    }
    if (callee->property) {
        Fail(name, std::format("속성은 괄호 없이 읽는다: {}", name.text));
    }
    // 멈출 수 없는 핸들러에서 멈출 수 있는(exit 면 go 할 수 있는) 함수를 부르면 안 된다. 까닭까지 가는 길을 보인다
    if (const FunctionInfo* fn = callee->function) {
        if (!noSuspend_.empty() && fn->mayWait) {
            Fail(name, std::format("{} 에서는 멈출 수 있는 함수를 부를 수 없다: {}", noSuspend_, EffectPath(*fn, true)));
        }
        if (!noGo_.empty() && fn->mayGo) {
            Fail(name, std::format("{} 에서는 go 할 수 있는 함수를 부를 수 없다: {}", noGo_, EffectPath(*fn, false)));
        }
    }
    // CALLHOST 의 B(인자 수)가 8비트다
    if (callee->host && count + receiverOffset > 255) {
        Fail(call.token, "인자가 너무 많다(255개를 넘는다)");
    }
    if (callee->formatParam >= static_cast<int>(receiverOffset)) {
        size_t fmtIndex = static_cast<size_t>(callee->formatParam) - receiverOffset;
        if (fmtIndex < count) {
            const Expr& fmtArg = *call.args[fmtIndex];
            if (TypeOf(fmtArg) == StaticType::String) {
                if (std::optional<Value> constant = ConstantValue(fmtArg);
                    constant && constant->type == ValueType::String) {
                    size_t formatArgs = count - fmtIndex - 1;
                    if (std::optional<std::string> error =
                            ValidateFormatString(strings_.Get(constant->stringId), formatArgs)) {
                        Fail(fmtArg.token, *error);
                    }
                }
            }
        }
    }
    return std::move(*callee);
}

// 인자를 base, base+1, … 에 차례로 계산하고 CALL(호스트 함수면 CALLHOST)을 낸다. 결과는 base 에 남는다.
// VM 은 base 를 불린 함수의 r0 으로 삼는다. 그래서 인자가 복사 없이 그대로 불린 함수의 인자 레지스터가 된다
void Compiler::EmitCall(const Expr& call, const Callee& callee, int base) {
    size_t totalArgs = call.args.size() + (callee.hasReceiver ? 1 : 0);
    if (callee.hasReceiver) {
        CompileInto(*call.left->left, base);
        for (size_t i = 0; i < call.args.size(); i++) {
            int reg = Allocate(call.args[i]->token);
            if (failed_) {
                return;
            }
            LOOM_ASSERT(reg == base + 1 + static_cast<int>(i), "인자 레지스터가 이어지지 않는다");
            EmitArgument(*call.args[i], callee.ParamType(i + 1), reg);
            if (failed_) {
                return;
            }
        }
    } else {
        for (size_t i = 0; i < call.args.size(); i++) {
            int reg = i == 0 ? base : Allocate(call.args[i]->token);
            if (failed_) {
                return;
            }
            LOOM_ASSERT(reg == base + static_cast<int>(i), "인자 레지스터가 이어지지 않는다");
            EmitArgument(*call.args[i], callee.ParamType(i), reg);
            if (failed_) {
                return;
            }
        }
    }
    if (callee.host) {
        if (callee.variadic) {
            Emit(EncodeABx(Op::CallHostV, base, callee.index), call.token);
            Emit(static_cast<Instruction>(totalArgs), call.token);
        } else {
            Emit(EncodeABx(Op::CallHost, base, callee.index), call.token);
        }
    } else {
        Emit(EncodeABx(Op::Call, base, callee.index), call.token);
    }
}

// 인자 하나를 reg 에 계산한다. 인자 타입에 넣을 수 있어야 한다(타입을 적은 변수에 넣을 때와 같은 규칙).
// 불린 쪽은 다시 보지 않는다: 호스트 함수는 받은 값을 그대로 C++ 타입으로 꺼낸다
void Compiler::EmitArgument(const Expr& arg, Type expected, int reg) {
    Type actual = TypeOf(arg);
    if (!Assignable(actual, expected)) {
        Fail(arg.token, std::format("인자 타입이 맞지 않는다(기대: {}, 받은 값: {})", TypeName(expected),
                                    TypeName(actual)));
    }
    CompileAs(arg, expected, reg);
}

// 값이 필요한 호출. 결과 자리가 맨 위의 임시 레지스터면 거기서부터 인자를 놓아 MOVE 를 아낀다(return f(x), int y = f(x))
void Compiler::CompileCall(const Expr& call, int target) {
    Callee callee = CheckedCall(call);
    if (failed_) {
        return;
    }
    int mark = freeRegister_;
    bool reuse = IsTemporary(target) && target == freeRegister_ - 1;
    int base = reuse ? target : Allocate(call.token);
    EmitCall(call, callee, base);
    if (base != target) {
        Emit(EncodeABC(Op::Move, target, base, 0), call.token);
    }
    Release(mark);
}

// 언어 내장 함수 Seconds(ticks): 인자는 틱 수(int) 하나다
void Compiler::CheckSecondsCall(const Expr& call) {
    if (call.args.size() != 1) {
        Fail(call.token, std::format("{} 는 인자를 1개 받는다(받은 수: {})", kSecondsName, call.args.size()));
        return;
    }
    if (Type ticks = TypeOf(*call.args[0]); ticks != StaticType::Int) {
        Fail(call.args[0]->token,
             std::format("{} 의 틱 수는 int 여야 한다(받은 값: {})", kSecondsName, TypeName(ticks)));
    }
}

// Seconds(ticks) 는 ticks 를 실수로 바꿔 TickRate 로 나눈다(TOFLOAT, LOADK, DIVF). 인자가 상수면 CompileInto 가 이미 접었다.
// target 이 지역 변수여도 마지막 DIVF 만 target 에 쓴다
void Compiler::CompileSeconds(const Expr& call, int target) {
    int mark = freeRegister_;
    int ticks = FirstOperand(*call.args[0], StaticType::Float, target);
    int rate = Allocate(call.token);
    if (failed_) {
        Release(mark);
        return;
    }
    LoadConstant(Value::Float(static_cast<double>(options_.tickRate)), rate, call.token);
    Emit(EncodeABC(Op::DivF, target, ticks, rate), call.token);
    Release(mark);
}

// ---- 지역 변수에 넣기와 타입 검사 ---------------------------------------------------------------------------------

// 값을 지역 변수의 레지스터에 바로 계산한다. MOVE 가 필요 없다
void Compiler::Store(const Local& local, const Expr& value) {
    CheckAssignable(local.declared, TypeOf(value), value.token);
    CompileAs(value, local.declared, local.reg);
}

void Compiler::CheckAssignable(Type declared, Type actual, const Token& at) {
    if (!Assignable(actual, declared)) {
        Fail(at, std::format("{} 변수에 넣을 수 없는 값이다: {}", TypeName(declared), TypeName(actual)));
    }
}

// value 를 want 타입의 값으로 target 에 계산한다. 넣을 수 있는지(Assignable)는 부른 쪽이 확인했다.
// int 를 float 자리에 넣으면 바꾼다: 정수 상수는 컴파일 타임에 실수 상수로(float f = 1; → LOADK 1.0), 그 밖에는 TOFLOAT 로
void Compiler::CompileAs(const Expr& value, Type want, int target) {
    if (want == StaticType::Object && TypeOf(value) == StaticType::Nil) {
        LoadConstant(Value::Handle(ObjectHandle::Null()), target, value.token);
        return;
    }
    if (want != StaticType::Float || !IsIntLike(TypeOf(value))) {
        CompileInto(value, target);
        return;
    }
    std::optional<Value> constant = ConstantValue(value);
    if (constant) {
        LoadConstant(Value::Float(static_cast<double>(constant->integer)), target, value.token);
        return;
    }
    // 지역 변수면 그 레지스터에서 바로 바꿔 넣는다(MOVE 없음). 그 밖에는 target 에 계산한 뒤 그 자리에서 바꾼다
    int source = target;
    if (IsLocalName(value)) {
        source = Resolve(value.token).reg;
    } else {
        CompileInto(value, target);
    }
    Emit(EncodeABC(Op::ToFloat, target, source, 0), value.token);
}

// ---- 타입 검사 -----------------------------------------------------------------------------------------------

// 식의 컴파일 타임 타입. 타입이 맞지 않는 식은 여기서 컴파일 오류가 된다. 코드를 내는 CompileInto 가 먼저 부르므로
// 컴파일되는 식은 모두 검사를 거친다. 한 번 정한 타입은 기억해 둔다
Type Compiler::TypeOf(const Expr& e) {
    if (auto it = types_.find(&e); it != types_.end()) {
        return it->second;
    }
    Type type = ComputeType(e);
    types_.emplace(&e, type);
    return type;
}

Type Compiler::ComputeType(const Expr& e) {
    switch (e.kind) {
        case ExprKind::Int:
        case ExprKind::Seconds: return StaticType::Int;
        case ExprKind::Float: return StaticType::Float;
        case ExprKind::String: return StaticType::String;
        case ExprKind::True:
        case ExprKind::False: return StaticType::Bool;
        case ExprKind::Nil: return StaticType::Nil;
        // 이름은 지역 변수 → 상수 → 필드 → 호스트 속성 순서로 찾는다. 상수 배열 이름은 그 배열을 가리키는 표 참조다
        case ExprKind::Name:
            if (const Local* local = FindLocal(e.token.text)) {
                return local->declared;
            }
            if (const ConstInfo* c = FindConst(e.token.text)) {
                return c->type;
            }
            if (const FieldContext* field = FindField(e.token.text)) {
                return field->type;
            }
            if (int property = FindProperty(e.token.text); property >= 0) {
                return HostReturnType(module_.host, module_.host.At(property));
            }
            if (FindSignal(e.token.text) >= 0) {
                Fail(e.token, std::format("시그널은 값이 아니다: {}", e.token.text));
            }
            if (FindEnumVisible(e.token.text)) {
                Fail(e.token, std::format("enum 이름은 단독으로 쓸 수 없다: {}", e.token.text));
                return StaticType::Int;
            }
            if (const ConstArrayInfo* arr = FindConstArray(e.token.text)) {
                return ArrayOf(arr->recordIndex >= 0 ? Type{StaticType::Record, arr->recordIndex} : arr->elementType);
            }
            return Resolve(e.token).declared;
        case ExprKind::Unary: {
            Type operand = TypeOf(*e.left);
            if (e.token.kind == TokenKind::Bang) {
                if (operand != StaticType::Bool) {
                    Fail(e.token, std::format("'!' 는 bool 에만 쓴다(받은 값: {})", TypeName(operand)));
                }
                return StaticType::Bool;
            }
            if (!IsNumber(operand) && operand != StaticType::Vec2 && operand != StaticType::Vec3 &&
                operand != StaticType::Vec4 && operand != StaticType::Quat) {
                Fail(e.token, std::format("계산할 수 없다: -{}", TypeName(operand)));
            }
            return operand;
        }
        case ExprKind::Binary:
            if (!IsLogical(e.token.kind) && !BinaryOperator(e.token.kind)) {
                Fail(e.token, std::format("'{}' 는 아직 지원하지 않는다", e.token.text));
            }
            return BinaryType(e.token, TypeOf(*e.left), TypeOf(*e.right));
        case ExprKind::Ternary: {
            CheckCondition(*e.left, e.left->token);
            Type a = TypeOf(*e.right);
            Type b = TypeOf(*e.third);
            if (a == b) {
                return a;
            }
            // int 와 float 가 섞이면 float 다. int 쪽을 실수로 바꿔 넣는다(CompileTernary)
            if (IsNumber(a) && IsNumber(b)) {
                return StaticType::Float;
            }
            if ((a == StaticType::Object && b == StaticType::Nil) ||
                (a == StaticType::Nil && b == StaticType::Object)) {
                return StaticType::Object;
            }
            Fail(e.token, std::format("삼항의 두 갈래 타입이 다르다: {}, {}", TypeName(a), TypeName(b)));
            return a;
        }
        case ExprKind::Call: {
            if (IsSecondsCall(e)) {
                CheckSecondsCall(e);
                return StaticType::Float;
            }
            Callee callee = CheckedCall(e);
            if (callee.isVoid) {
                Fail(e.token, std::format("void 함수는 값을 돌려주지 않는다: {}", DisplaySymbolName(callee.name)));
            }
            return callee.returns;
        }
        case ExprKind::Wait: {
            if (!noSuspend_.empty()) {
                Fail(e.token, std::format("{} 에서는 기다릴 수 없다", noSuspend_));
            }
            if (e.left) {
                if (Type ticks = TypeOf(*e.left); ticks != StaticType::Int) {
                    Fail(e.left->token, std::format("wait 의 틱 수는 int 여야 한다(받은 값: {})", TypeName(ticks)));
                }
            }
            NoSuspend scope(*this, "until");
            CheckCondition(*e.right, e.right->token);
            return StaticType::Bool;
        }
        case ExprKind::Self:
            if (!script_) {
                Fail(e.token, "self 는 스크립트 안에서만 쓸 수 있다");
            }
            return StaticType::Object;
        case ExprKind::IsState:
            if (!script_) {
                Fail(e.token, "state 비교는 스크립트 안에서만 쓸 수 있다");
            }
            if (FindState(e.token.text) < 0) {
                Fail(e.token, std::format("없는 상태다: {}", e.token.text));
            }
            return StaticType::Bool;
        case ExprKind::Construct: {
            Type type = DeclaredType(e.token.kind);
            if (!ConstructArgCountOk(e)) {
                if (e.token.kind == TokenKind::KwColor) {
                    Fail(e.token, std::format("color 는 인자를 3개 또는 4개 받는다(받은 수: {})", e.args.size()));
                }
                size_t expected = type == StaticType::Vec2 ? 2 : type == StaticType::Vec3 ? 3 : 4;
                Fail(e.token, std::format("{} 는 인자를 {}개 받는다(받은 수: {})", e.token.text, expected,
                                          e.args.size()));
            }
            for (const ExprPtr& arg : e.args) {
                Type t = TypeOf(*arg);
                if (!IsNumber(t)) {
                    Fail(arg->token,
                         std::format("{} 성분은 수여야 한다(받은 값: {})", e.token.text, TypeName(t)));
                }
            }
            return type;
        }
        case ExprKind::Member: {
            if (e.left->kind == ExprKind::Name) {
                if (IsVisibleNamespace(e.left->token.text)) {
                    const std::string_view ns = e.left->token.text;
                    if (const ConstInfo* c = module_.FindGlobalConst(e.token.text, currentFile_, ns)) {
                        return c->type;
                    }
                    if (const ConstArrayInfo* arr = module_.FindGlobalConstArray(e.token.text, currentFile_, ns)) {
                        return ArrayOf(arr->recordIndex >= 0 ? Type{StaticType::Record, arr->recordIndex} : arr->elementType);
                    }
                    if (module_.FindEnum(e.token.text, currentFile_, ns)) {
                        Fail(e.token, std::format("enum 이름은 단독으로 쓸 수 없다: {}.{}", ns, e.token.text));
                        return StaticType::Int;
                    }
                    Fail(e.token, std::format("{} 에 없는 멤버다: {}", ns, e.token.text));
                    return StaticType::Int;
                }
                if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                    if (!en->FindMember(e.token.text)) {
                        Fail(e.token, std::format("{} 에 없는 멤버다: {}", DisplaySymbolName(en->name), e.token.text));
                    }
                    return {StaticType::Enum, module_.FindEnumIndex(e.left->token.text, currentFile_)};
                }
                if (FindConstArray(e.left->token.text)) {
                    if (e.token.text != "Length") {
                        Fail(e.token, std::format("상수 배열에 없는 멤버다: {}", e.token.text));
                    }
                    return StaticType::Int;
                }
            } else if (e.left->kind == ExprKind::Member && e.left->left->kind == ExprKind::Name &&
                       IsVisibleNamespace(e.left->left->token.text)) {
                const std::string_view ns = e.left->left->token.text;
                if (const EnumInfo* en = module_.FindEnum(e.left->token.text, currentFile_, ns)) {
                    if (!en->FindMember(e.token.text)) {
                        Fail(e.token, std::format("{} 에 없는 멤버다: {}", DisplaySymbolName(en->name), e.token.text));
                    }
                    return {StaticType::Enum, module_.FindEnumIndex(e.left->token.text, currentFile_, ns)};
                }
                if (module_.FindGlobalConstArray(e.left->token.text, currentFile_, ns)) {
                    if (e.token.text != "Length") {
                        Fail(e.token, std::format("상수 배열에 없는 멤버다: {}", e.token.text));
                    }
                    return StaticType::Int;
                }
            }
            Type obj = TypeOf(*e.left);
            std::string_view m = e.token.text;
            if (obj.Is(StaticType::Array)) {
                if (m != "Length") {
                    Fail(e.token, std::format("상수 배열에 없는 멤버다: {}", m));
                }
                return StaticType::Int;
            }
            if (obj.Is(StaticType::Record)) {
                const RecordInfo& rec = module_.records[obj.index];
                int fi = rec.FindField(m);
                if (fi < 0) {
                    Fail(e.token, std::format("{} 에 없는 필드다: {}", DisplaySymbolName(rec.name), m));
                    return StaticType::Int;
                }
                return rec.fields[fi].type;
            }
            if (obj.Is(StaticType::Vec2)) {
                if (m != "x" && m != "y") {
                    Fail(e.token, std::format("vec2 에 없는 멤버다: {}", m));
                }
                return StaticType::Float;
            }
            if (obj.Is(StaticType::Vec3)) {
                if (m != "x" && m != "y" && m != "z") {
                    Fail(e.token, std::format("vec3 에 없는 멤버다: {}", m));
                }
                return StaticType::Float;
            }
            if (obj.Is(StaticType::Vec4) || obj.Is(StaticType::Quat)) {
                if (m != "x" && m != "y" && m != "z" && m != "w") {
                    Fail(e.token, std::format("{} 에 없는 멤버다: {}", TypeName(obj), m));
                }
                return StaticType::Float;
            }
            if (obj.Is(StaticType::Color)) {
                if (m != "r" && m != "g" && m != "b" && m != "a") {
                    Fail(e.token, std::format("color 에 없는 멤버다: {}", m));
                }
                return StaticType::Float;
            }
            if (obj.Is(StaticType::Object)) {
                int index = module_.host.IndexOfObjectMember(e.token.text);
                if (index < 0) {
                    Fail(e.token, std::format("object 에 없는 멤버다: {}", e.token.text));
                    return StaticType::Int;
                }
                const HostFunction& fn = module_.host.At(index);
                if (!fn.property) {
                    Fail(e.token, std::format("메서드는 괄호를 붙여 불러야 한다: {}", e.token.text));
                    return StaticType::Int;
                }
                return HostReturnType(module_.host, fn);
            }
            Fail(e.token, std::format("{} 에서는 멤버에 접근할 수 없다", TypeName(obj)));
            return StaticType::Int;
        }
        case ExprKind::Index: {
            const ConstArrayInfo* directArr = nullptr;
            if (e.left->kind == ExprKind::Name) {
                directArr = FindConstArray(e.left->token.text);
            } else if (e.left->kind == ExprKind::Member && e.left->left->kind == ExprKind::Name &&
                       IsVisibleNamespace(e.left->left->token.text)) {
                directArr = module_.FindGlobalConstArray(e.left->token.text, currentFile_, e.left->left->token.text);
            }
            if (directArr) {
                if (directArr->invalid) {
                    return StaticType::Int;
                }
                Type idxType = TypeOf(*e.right);
                if (!IsIntLike(idxType)) {
                    Fail(e.right->token,
                         std::format("배열 첨자는 int 여야 한다(받은 값: {})", TypeName(idxType)));
                } else if (std::optional<Value> idx = ConstantValue(*e.right)) {
                    if (idx->integer < 0 || static_cast<size_t>(idx->integer) >= directArr->length) {
                        Fail(e.right->token,
                             std::format("배열 범위를 벗어났다(인덱스: {}, 길이: {})", idx->integer,
                                         directArr->length));
                    }
                }
                return directArr->recordIndex >= 0 ? Type{StaticType::Record, directArr->recordIndex} : directArr->elementType;
            }
            // 상수 배열 이름이 아닌 표 참조(변수·인자·호출·삼항)는 실행 중에 INDEX 로 읽는다. 범위는 VM 이 본다
            Type array = TypeOf(*e.left);
            if (failed_) {
                return StaticType::Int;
            }
            if (!array.Is(StaticType::Array)) {
                Fail(e.token, std::format("{} 에는 첨자를 쓸 수 없다", TypeName(array)));
                return StaticType::Int;
            }
            if (Type idxType = TypeOf(*e.right); !IsIntLike(idxType)) {
                Fail(e.right->token, std::format("배열 첨자는 int 여야 한다(받은 값: {})", TypeName(idxType)));
            }
            return ElementOf(array);
        }
        case ExprKind::RecordInit:
            Fail(e.token, "레코드 초기화는 상수 레코드 선언에서만 쓸 수 있다");
            return StaticType::Int;
    }
    LOOM_UNREACHABLE("모르는 식 종류");
}

// 이항 연산(복합 대입 += 도)의 결과 타입. 피연산자 타입이 맞지 않으면 컴파일 오류다. 식 모양으로 알린다: "계산할 수 없다: string - int"
//   + - * / %   수끼리. 정수끼리면 int, 섞이면 float(VM 의 규칙과 같다)
//   < <= > >=   수끼리. bool
//   == !=       같은 타입끼리, 또는 수끼리(1 == 1.0). bool
//   && ||       bool 끼리. bool
Type Compiler::BinaryType(const Token& op, Type a, Type b) {
    bool numbers = IsNumber(a) && IsNumber(b);
    const char* verb = "계산할";
    if (IsLogical(op.kind)) {
        if (a.Is(StaticType::Bool) && b.Is(StaticType::Bool)) {
            return StaticType::Bool;
        }
    } else if (op.kind == TokenKind::EqualEqual || op.kind == TokenKind::BangEqual) {
        verb = "비교할";
        if (a == b || (numbers && !(a.Is(StaticType::Enum) && b.Is(StaticType::Enum) && a != b)) ||
            (a.Is(StaticType::Object) && b.Is(StaticType::Nil)) ||
            (a.Is(StaticType::Nil) && b.Is(StaticType::Object))) {
            return StaticType::Bool;
        }
    } else if (IsComparison(op.kind)) {
        verb = "비교할";
        if (numbers) {
            return StaticType::Bool;
        }
    } else if (numbers) {
        return IsIntLike(a) && IsIntLike(b) ? StaticType::Int : StaticType::Float;
    } else if (IsVectorLike(a) && a == b && (op.kind == TokenKind::Plus || op.kind == TokenKind::Minus)) {
        return a;
    } else if (((IsVectorLike(a) && IsNumber(b)) || (IsNumber(a) && IsVectorLike(b))) &&
               op.kind == TokenKind::Star) {
        return IsVectorLike(a) ? a : b;
    } else if (IsVectorLike(a) && IsNumber(b) && op.kind == TokenKind::Slash) {
        return a;
    } else if (a.Is(StaticType::Color) && b.Is(StaticType::Color) && op.kind == TokenKind::Star) {
        return StaticType::Color;
    } else if (a.Is(StaticType::Quat) && b.Is(StaticType::Quat) && op.kind == TokenKind::Star) {
        return StaticType::Quat;
    } else if (a.Is(StaticType::Quat) && b.Is(StaticType::Vec3) && op.kind == TokenKind::Star) {
        return StaticType::Vec3;
    } else if (a.Is(StaticType::String) && b.Is(StaticType::String) && op.kind == TokenKind::Plus) {
        return StaticType::String;
    }
    Fail(op, std::format("{} 수 없다: {} {} {}", verb, TypeName(a), op.text, TypeName(b)));
    return StaticType::Int;
}

// ---- 식 -----------------------------------------------------------------------------------------------------

// 식의 값이 든 레지스터를 돌려준다. 지역 변수면 그 레지스터 그대로(명령 없음), 아니면 새 임시에 계산한다.
// 이것이 레지스터 머신의 이득이다: c = a + b 가 ADD rc ra rb 하나다
int Compiler::Operand(const Expr& e) {
    if (IsLocalName(e)) {
        return Resolve(e.token).reg;
    }
    int reg = Allocate(e.token);
    CompileInto(e, reg);
    return reg;
}

// Operand 와 같되 값을 as 타입으로 둔다. int 를 float 로 써야 하면 임시에 바꿔 넣는다(정수 상수는 실수 상수로)
int Compiler::OperandAs(const Expr& e, Type as) {
    if (!NeedsFloat(e, as)) {
        return Operand(e);
    }
    int reg = Allocate(e.token);
    CompileAs(e, as, reg);
    return reg;
}

bool Compiler::NeedsFloat(const Expr& e, Type as) {
    return as == StaticType::Float && IsIntLike(TypeOf(e));
}

// NEGI·NEGF·NEGV·NOT 중 무엇인가
Op Compiler::UnaryOp(const Expr& e) {
    if (e.token.kind == TokenKind::Bang) {
        return Op::Not;
    }
    Type t = TypeOf(*e.left);
    if (t == StaticType::Vec2 || t == StaticType::Vec3 || t == StaticType::Vec4 || t == StaticType::Quat) {
        return Op::NegV;
    }
    return t == StaticType::Float ? Op::NegF : Op::NegI;
}

// 첫 피연산자를 둘 레지스터. target 이 임시면 거기 바로 계산해 레지스터 하나를 아끼고,
// 지역 변수면 따로 계산한다(x = 1 + x 에서 1 을 x 자리에 먼저 쓰면 오른쪽 x 가 망가진다).
// as 가 float 이고 값이 int 면 바꿔 넣는다. 지역 변수도 바꿔야 하니 target 이 임시면 거기에 TOFLOAT 로 넣는다
int Compiler::FirstOperand(const Expr& e, Type as, int target) {
    if ((!IsLocalName(e) || NeedsFloat(e, as)) && IsTemporary(target)) {
        CompileAs(e, as, target);
        return target;
    }
    return OperandAs(e, as);
}

// 식 e 의 값을 레지스터 target 에 남기는 코드를 낸다.
// target 이 지역 변수면 마지막 명령 하나만 target 에 쓴다. 그래서 x = y + x 처럼 자기를 읽는 식이 안전하다
void Compiler::CompileInto(const Expr& e, int target) {
    TypeOf(e);  // 타입 검사. 틀리면 여기서 컴파일 오류다. 아래에서 안쪽 식의 타입을 다시 물어도 기억해 둔 값이다
    if (failed_) {
        return;
    }
    // 상수 식은 계산한 값 하나를 싣는다. 10 * 60 * 60 은 LOADK 36000 하나다
    if (std::optional<Value> constant = ConstantValue(e)) {
        LoadValue(*constant, target, e.token);
        return;
    }
    switch (e.kind) {
        case ExprKind::Int:
        case ExprKind::Float:
        case ExprKind::Seconds:
        case ExprKind::String:
        case ExprKind::True:
        case ExprKind::False:
        case ExprKind::Nil: LOOM_UNREACHABLE("리터럴은 상수 접기에서 처리했어야 한다");
        case ExprKind::Name: {
            if (const FieldContext* field = FindField(e.token.text); field && !IsLocalName(e)) {
                Emit(EncodeABC(Op::GetF, target, field->index, 0), e.token);
                return;
            }
            // 속성: 인자 없는 호스트 함수 호출이다. 결과만 target 에 쓰므로 target 이 지역 변수여도 된다
            if (int property = FindProperty(e.token.text); property >= 0 && !IsLocalName(e)) {
                Emit(EncodeABx(Op::CallHost, target, property), e.token);
                return;
            }
            // 상수 배열 이름은 ConstantValue 가 표 참조 값으로 실었다. 여기 오는 것은 선언에서 이미 오류가 난 배열이다
            if (!IsLocalName(e) && FindConstArray(e.token.text)) {
                return;
            }
            int reg = Resolve(e.token).reg;
            if (reg != target) {
                Emit(EncodeABC(Op::Move, target, reg, 0), e.token);
            }
            return;
        }
        case ExprKind::Unary: {
            int mark = freeRegister_;
            int operand = FirstOperand(*e.left, TypeOf(*e.left), target);
            Emit(EncodeABC(UnaryOp(e), target, operand, 0), e.token);
            Release(mark);
            return;
        }
        case ExprKind::Binary:
            if (IsLogical(e.token.kind)) {
                CompileLogical(e, target);
            } else {
                CompileBinary(e, target);
            }
            return;
        case ExprKind::Ternary: CompileTernary(e, target); return;
        case ExprKind::Call:
            if (IsSecondsCall(e)) {
                CompileSeconds(e, target);
            } else {
                CompileCall(e, target);
            }
            return;
        case ExprKind::Wait: CompileWaitUntil(e, target); return;
        case ExprKind::Self: Emit(EncodeABC(Op::Self, target, 0, 0), e.token); return;
        case ExprKind::IsState: {
            int index = FindState(e.token.text);
            Emit(EncodeABx(Op::IsState, target, index), e.token);
            if (e.intValue == 0) {
                Emit(EncodeABC(Op::Not, target, target, 0), e.token);
            }
            return;
        }
        case ExprKind::Construct: {
            if (!ConstructArgCountOk(e)) {
                return;  // 인자 수 오류는 TypeOf 가 알렸다
            }
            int mark = freeRegister_;
            if (e.token.kind == TokenKind::KwVec2) {
                int x = FirstOperand(*e.args[0], StaticType::Float, target);
                int y = OperandAs(*e.args[1], StaticType::Float);
                Emit(EncodeABC(Op::MakeVec2, target, x, y), e.token);
                Release(mark);
                return;
            }
            int count = e.token.kind == TokenKind::KwVec3 ? 3 : 4;
            int base = freeRegister_;
            for (int i = 0; i < count; i++) {
                Allocate(e.token);
            }
            for (size_t i = 0; i < e.args.size(); i++) {
                CompileAs(*e.args[i], StaticType::Float, base + static_cast<int>(i));
            }
            if (e.token.kind == TokenKind::KwColor && e.args.size() == 3) {
                LoadConstant(Value::Float(1.0), base + 3, e.token);
            }
            Op op = Op::MakeVec3;
            switch (e.token.kind) {
                case TokenKind::KwVec3: op = Op::MakeVec3; break;
                case TokenKind::KwVec4: op = Op::MakeVec4; break;
                case TokenKind::KwQuat: op = Op::MakeQuat; break;
                case TokenKind::KwColor: op = Op::MakeColor; break;
                default: break;
            }
            Emit(EncodeABC(op, target, base, 0), e.token);
            Release(mark);
            return;
        }
        case ExprKind::Member: {
            if (e.left->kind == ExprKind::Name) {
                if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                    if (const int64_t* val = en->FindMember(e.token.text)) {
                        Emit(EncodeABx(Op::LoadK, target, Constant(Value::Int(*val), e.token)), e.token);
                    }
                    return;
                }
                if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                    if (e.token.text == "Length") {
                        Emit(EncodeABx(Op::LoadK, target,
                                       Constant(Value::Int(static_cast<int64_t>(arr->length)), e.token)),
                             e.token);
                    }
                    return;
                }
            }
            Type objType = TypeOf(*e.left);
            // 표 참조의 길이. 가리키는 배열을 실행 중에 알므로 LEN 으로 읽는다. target 에는 마지막 명령만 쓴다
            if (objType.Is(StaticType::Array)) {
                int mark = freeRegister_;
                int array = FirstOperand(*e.left, objType, target);
                Emit(EncodeABC(Op::Len, target, array, 0), e.token);
                Release(mark);
                return;
            }
            if (objType.Is(StaticType::Record)) {
                const RecordInfo& rec = module_.records[objType.index];
                int fi = rec.FindField(e.token.text);
                if (fi >= 0 && static_cast<size_t>(fi) < rec.fieldArrayIndices.size()) {
                    CompileInto(*e.left, target);
                    Emit(EncodeABx(Op::LoadElem, target, rec.fieldArrayIndices[fi]), e.token);
                }
                return;
            }
            if (objType.Is(StaticType::Object)) {
                int index = module_.host.IndexOfObjectMember(e.token.text);
                int mark = freeRegister_;
                bool reuse = IsTemporary(target) && target == freeRegister_ - 1;
                int base = reuse ? target : Allocate(e.token);
                CompileInto(*e.left, base);
                Emit(EncodeABx(Op::CallHost, base, index), e.token);
                if (base != target) {
                    Emit(EncodeABC(Op::Move, target, base, 0), e.token);
                }
                Release(mark);
                return;
            }
            int mark = freeRegister_;
            int obj = FirstOperand(*e.left, TypeOf(*e.left), target);
            std::string_view m = e.token.text;
            Op op = Op::GetX;
            if (m == "y" || m == "g") {
                op = Op::GetY;
            } else if (m == "z" || m == "b") {
                op = Op::GetZ;
            } else if (m == "w" || m == "a") {
                op = Op::GetW;
            }
            Emit(EncodeABC(op, target, obj, 0), e.token);
            Release(mark);
            return;
        }
        case ExprKind::Index: {
            const ConstArrayInfo* arr = nullptr;
            if (e.left->kind == ExprKind::Name) {
                arr = FindConstArray(e.left->token.text);
            } else if (e.left->kind == ExprKind::Member && e.left->left->kind == ExprKind::Name &&
                       IsVisibleNamespace(e.left->left->token.text)) {
                arr = module_.FindGlobalConstArray(e.left->token.text, currentFile_, e.left->left->token.text);
            }
            // 표 참조: 표와 첨자를 각자 레지스터에 두고 INDEX 하나. 지역 변수 target 에는 마지막 명령만 쓴다
            if (!arr) {
                int mark = freeRegister_;
                int array = FirstOperand(*e.left, TypeOf(*e.left), target);
                int index = Operand(*e.right);
                Emit(EncodeABC(Op::Index, target, array, index), e.token);
                Release(mark);
                return;
            }
            if (arr->invalid) {
                return;
            }
            CompileInto(*e.right, target);
            if (arr->recordIndex >= 0) {
                Emit(EncodeABx(Op::CheckBounds, target, static_cast<int>(arr->length)), e.token);
                if (arr->rowStart > 0) {
                    int mark = freeRegister_;
                    int offset = Allocate(e.token);
                    Emit(EncodeABx(Op::LoadK, offset,
                                   Constant(Value::Int(static_cast<int64_t>(arr->rowStart)), e.token)),
                         e.token);
                    Emit(EncodeABC(Op::AddI, target, target, offset), e.token);
                    Release(mark);
                }
                return;
            }
            Emit(EncodeABx(Op::LoadElem, target, arr->arrayIndex), e.token);
            return;
        }
        case ExprKind::RecordInit: return;
    }
}

// a && b: a 가 거짓이면 b 를 계산하지 않고 a(false)가 결과다. a || b 는 a 가 참이면 그렇다(짧은 계산).
//   target = a;  JMPF target → 끝;  target = b;  끝:
// target 에 두 번 쓰므로(a 를 먼저 쓰고 b 를 나중에) target 이 지역 변수면 안전하지 않다. x = a && x 에서 x 가 먼저 덮인다.
// 그래서 지역 변수 자리면 임시에 계산한 뒤 MOVE 로 옮긴다
void Compiler::CompileLogical(const Expr& e, int target) {
    if (!IsTemporary(target)) {
        int mark = freeRegister_;
        int temp = Allocate(e.token);
        CompileLogical(e, temp);
        Emit(EncodeABC(Op::Move, target, temp, 0), e.token);
        Release(mark);
        return;
    }
    bool isAnd = e.token.kind == TokenKind::AndAnd;
    CompileInto(*e.left, target);
    size_t skip = EmitJump(isAnd ? Op::JmpF : Op::JmpT, target, e.token);
    CompileInto(*e.right, target);
    PatchJump(skip, Here());
}

// wait [n] until c. 조건을 틱마다 다시 계산하는 고리다. 새 명령 없이 WAIT 1 로 한 틱씩 쉰다.
//   [남은 = n]  하나 = 1
//   처음: 조건이 거짓이면 쉼으로 → JMP 참
//   쉼:   [남은 <= 0 이면 거짓으로]  WAIT 하나  [남은 -= 1]  JMP 처음
//   참:   target = true  [JMP 끝   거짓: target = false]  끝:
// 조건은 들어올 때 한 번, 그 뒤 틱마다 본다. n 틱이 다 지난 틱에도 조건을 먼저 본다. 그래서 조건이 끝내 거짓이면 wait n 과 같은 틱에 풀린다.
// target 에는 갈래마다 마지막에 한 번만 쓰므로 지역 변수여도 안전하다. 남은 틱 수는 지역 변수여도 임시에 복사해 줄인다
void Compiler::CompileWaitUntil(const Expr& e, int target) {
    int mark = freeRegister_;
    int remaining = -1;
    int zero = -1;
    if (e.left) {
        remaining = Allocate(e.token);
        CompileInto(*e.left, remaining);
        zero = Allocate(e.token);
        LoadConstant(Value::Int(0), zero, e.token);
    }
    int one = Allocate(e.token);
    LoadConstant(Value::Int(1), one, e.token);
    size_t start = Here();
    std::optional<size_t> toRest;
    {
        NoSuspend scope(*this, "until");
        toRest = JumpIfFalse(*e.right);
    }
    size_t toTrue = EmitJump(Op::Jmp, 0, e.token);
    PatchJump(toRest, Here());
    std::optional<size_t> toFalse;
    if (e.left) {
        int expired = Allocate(e.token);
        Emit(EncodeABC(Op::LeI, expired, remaining, zero), e.token);
        toFalse = EmitJump(Op::JmpT, expired, e.token);
    }
    Emit(EncodeABC(Op::Wait, one, 0, 0), e.token);
    if (e.left) {
        Emit(EncodeABC(Op::SubI, remaining, remaining, one), e.token);
    }
    EmitJumpBack(start, e.token);
    PatchJump(toTrue, Here());
    LoadValue(Value::Bool(true), target, e.token);
    if (toFalse) {
        size_t toEnd = EmitJump(Op::Jmp, 0, e.token);
        PatchJump(toFalse, Here());
        LoadValue(Value::Bool(false), target, e.token);
        PatchJump(toEnd, Here());
    }
    Release(mark);
}

// c ? a : b. 두 갈래가 각자 target 에 마지막으로 한 번만 쓰므로 target 이 지역 변수여도 안전하다.
// int 와 float 가 섞이면 결과가 float 라서 int 쪽을 바꿔 넣는다
void Compiler::CompileTernary(const Expr& e, int target) {
    Type type = TypeOf(e);
    std::optional<size_t> skipThen = JumpIfFalse(*e.left);
    CompileAs(*e.right, type, target);
    size_t skipElse = EmitJump(Op::Jmp, 0, e.token);
    PatchJump(skipThen, Here());
    CompileAs(*e.third, type, target);
    PatchJump(skipElse, Here());
}

void Compiler::CompileBinary(const Expr& e, int target) {
    // 피연산자 타입으로 명령을 고른다(ADDI 인가 ADDF 인가). 섞이면 int 쪽을 바꿔 넣는다
    TypedBinary binary = SelectBinary(e.token.kind, TypeOf(*e.left), TypeOf(*e.right));
    // 두 피연산자를 각자 레지스터에 둔다(지역 변수면 그 자리 그대로). 계산 순서는 늘 왼쪽 먼저다
    int mark = freeRegister_;
    int left = FirstOperand(*e.left, binary.leftAs, target);
    int right = OperandAs(*e.right, binary.rightAs);
    if (binary.swap) {
        Emit(EncodeABC(binary.op, target, right, left), e.token);
    } else {
        Emit(EncodeABC(binary.op, target, left, right), e.token);
    }
    Release(mark);
}

}  // namespace loom::detail
