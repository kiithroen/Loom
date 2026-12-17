// 컴파일 타임 상수 평가(const·enum·record·상수 배열·필드 초기값·타입 기본값)와 상수 식 접기(ConstantValue)를 맡는다
#include "Loom/CompilerDetail.h"

#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

#include "Loom/Operations.h"

namespace loom::detail {

// 필드의 초기값. 상수 식이어야 한다(인스턴스를 만들 때 바로 채운다). 초기값이 없으면 타입의 기본값이다
Value Compiler::FieldInitial(const ScriptContext& script, const FieldContext& field) {
    forceFold_ = true;  // 상수 접기를 끈 컴파일(테스트)에서도 필드 초기값은 계산해야 한다
    script_ = &script;
    memberOwner_ = module_.MemberOwner(field.decl);
    currentFile_ = field.decl->name.file;
    const Expr* value = field.decl->value.get();
    if (!value) {
        return DefaultConstant(field.type);
    }
    std::optional<Value> constant = ConstantValue(*value);
    if (!constant) {
        Fail(value->token, "필드 초기값은 상수여야 한다");
        failed_ = false;
        return DefaultConstant(field.type);
    }
    Type actual = TypeOf(*value);
    if (failed_) {
        failed_ = false;
        return DefaultConstant(field.type);
    }
    if (!Assignable(actual, field.type)) {
        Fail(value->token, std::format("{} 필드에 넣을 수 없는 값이다: {}", TypeName(field.type),
                                       TypeName(actual)));
        failed_ = false;
        return DefaultConstant(field.type);
    }
    return ConvertConstant(*constant, field.type);
}

// const 선언의 초기값을 컴파일 타임에 계산한다
Value Compiler::EvalConst(const Stmt& decl, const ScriptContext* script, Type* outType) {
    ConstEvalGuard guard(*this, script);
    currentFile_ = decl.name.file;
    Type declared = ResolveType(decl.token, false, false, decl.typeQualifier);
    if (outType) {
        *outType = declared;
    }
    if (failed_) {
        return Value::Int(0);
    }
    if (declared.Is(StaticType::Record)) {
        RecordInfo& rec = module_.records[declared.index];
        if (rec.hasError) {
            return Value::Int(0);
        }
        module_.EnsureRecordArrays(declared.index);
        if (decl.value->kind == ExprKind::RecordInit) {
            std::vector<Value> row = EvalRecordInitRow(rec, *decl.value);
            size_t rowIdx = module_.moduleArrays[rec.fieldArrayIndices[0]].elements.size();
            for (size_t f = 0; f < rec.fields.size(); f++) {
                module_.moduleArrays[rec.fieldArrayIndices[f]].elements.push_back(row[f]);
            }
            return Value::Int(static_cast<int64_t>(rowIdx));
        }
        Type actual = TypeOf(*decl.value);
        if (!failed_ && actual != declared) {
            Fail(decl.value->token,
                 std::format("{} 상수에 넣을 수 없는 값이다: {}", TypeName(declared), TypeName(actual)));
        }
        std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*decl.value);
        if (!failed_ && !constant) {
            Fail(decl.value->token, "const 초기값은 상수여야 한다");
        }
        return failed_ ? Value::Int(0) : *constant;
    }
    if (decl.value->kind == ExprKind::RecordInit) {
        Fail(decl.value->token, "레코드 초기화는 레코드 상수에서만 쓸 수 있다");
        return DefaultConstant(declared);
    }
    Type actual = TypeOf(*decl.value);
    if (!failed_ && !Assignable(actual, declared)) {
        Fail(decl.value->token, std::format("{} 상수에 넣을 수 없는 값이다: {}", TypeName(declared),
                                            TypeName(actual)));
    }
    std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*decl.value);
    if (!failed_ && !constant) {
        Fail(decl.value->token, "const 초기값은 상수여야 한다");
    }
    return failed_ ? DefaultConstant(declared) : ConvertConstant(*constant, declared);
}

EnumInfo Compiler::EvalEnum(const Stmt& decl) {
    bool savedFold = forceFold_;
    forceFold_ = true;
    currentFile_ = decl.name.file;
    EnumInfo info;
    info.name = decl.name.text;
    int64_t nextValue = 0;
    bool hasNext = true;
    for (const StmtPtr& member : decl.body) {
        if (info.FindMember(member->name.text)) {
            Fail(member->name, std::format("{} 에 이미 있는 멤버다: {}", info.name, member->name.text));
            continue;
        }
        int64_t val = 0;
        if (member->value) {
            failed_ = false;
            Type t = TypeOf(*member->value);
            if (!failed_ && t != StaticType::Int) {
                Fail(member->value->token,
                     std::format("enum 멤버 값은 int 여야 한다(받은 값: {})", TypeName(t)));
            }
            std::optional<Value> c = failed_ ? std::nullopt : ConstantValue(*member->value);
            if (!failed_ && !c) {
                Fail(member->value->token, "enum 멤버 값은 상수여야 한다");
            }
            if (!failed_ && c) {
                val = c->integer;
            }
            failed_ = false;
        } else if (hasNext) {
            val = nextValue;
        } else {
            Fail(member->name, "enum 멤버 값이 int64 범위를 넘는다");
        }
        info.members.push_back({member->name.text, val});
        if (val < std::numeric_limits<int64_t>::max()) {
            nextValue = val + 1;
            hasNext = true;
        } else {
            hasNext = false;
        }
    }
    forceFold_ = savedFold;
    return info;
}

// record 선언을 검사해 RecordInfo 로 만든다
RecordInfo Compiler::EvalRecord(const Stmt& decl) {
    currentFile_ = decl.name.file;
    RecordInfo info{decl.name.text, {}};
    for (const Param& param : decl.params) {
        Type fieldType = ResolveType(param.type, false, false, param.typeQualifier);
        if (failed_) {
            info.hasError = true;
        } else if (fieldType.Is(StaticType::Object)) {
            Fail(param.type, "object 는 record 필드로 쓸 수 없다");
            info.hasError = true;
        } else if (fieldType.Is(StaticType::Record)) {
            Fail(param.type, "record 는 record 필드로 쓸 수 없다");
            info.hasError = true;
        } else if (info.FindField(param.name.text) >= 0) {
            Fail(param.name, std::format("이미 있는 필드다: {}", param.name.text));
            info.hasError = true;
        } else {
            info.fields.push_back({param.name.text, fieldType});
        }
        failed_ = false;
    }
    return info;
}

std::vector<Value> Compiler::EvalRecordInitRow(const RecordInfo& rec, const Expr& init) {
    size_t fieldCount = rec.fields.size();
    std::vector<Value> row(fieldCount, Value::Nil());
    if (init.fieldNames.empty()) {
        if (init.args.size() != fieldCount) {
            Fail(init.token, std::format("{} 필드는 {}개인데 {}개가 왔다", DisplaySymbolName(rec.name), fieldCount, init.args.size()));
        }
        for (size_t f = 0; f < fieldCount; f++) {
            if (f < init.args.size()) {
                failed_ = false;
                const Expr& arg = *init.args[f];
                Type actual = TypeOf(arg);
                Type expected = rec.fields[f].type;
                if (!failed_ && !Assignable(actual, expected)) {
                    Fail(arg.token, std::format("{} 필드 '{}' 에 넣을 수 없는 값이다: {}", DisplaySymbolName(rec.name),
                                                rec.fields[f].name, TypeName(actual)));
                }
                std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(arg);
                if (!failed_ && !constant) {
                    Fail(arg.token, "상수 배열 요소는 상수여야 한다");
                }
                if (!failed_ && constant) {
                    row[f] = ConvertConstant(*constant, expected);
                }
            }
        }
    } else {
        std::vector<bool> seen(fieldCount, false);
        for (size_t i = 0; i < init.args.size(); i++) {
            const Token& fname = init.fieldNames[i];
            int fi = rec.FindField(fname.text);
            if (fi < 0) {
                Fail(fname, std::format("{} 에 없는 필드다: {}", DisplaySymbolName(rec.name), fname.text));
                failed_ = false;
                continue;
            }
            if (seen[fi]) {
                Fail(fname, std::format("중복된 필드다: {}", fname.text));
                failed_ = false;
                continue;
            }
            seen[fi] = true;
            failed_ = false;
            const Expr& arg = *init.args[i];
            Type actual = TypeOf(arg);
            Type expected = rec.fields[fi].type;
            if (!failed_ && !Assignable(actual, expected)) {
                Fail(arg.token, std::format("{} 필드 '{}' 에 넣을 수 없는 값이다: {}", DisplaySymbolName(rec.name),
                                            rec.fields[fi].name, TypeName(actual)));
            }
            std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(arg);
            if (!failed_ && !constant) {
                Fail(arg.token, "상수 배열 요소는 상수여야 한다");
            }
            if (!failed_ && constant) {
                row[fi] = ConvertConstant(*constant, expected);
            }
        }
        for (size_t f = 0; f < fieldCount; f++) {
            if (!seen[f]) {
                Fail(init.token, std::format("{} 필드 '{}' 가 빠졌다", DisplaySymbolName(rec.name), rec.fields[f].name));
                failed_ = false;
            }
        }
    }
    return row;
}

// const[] 선언의 요소들을 컴파일 타임에 계산한다. record 배열이면 같은 레코드 타입의 통합 SoA 상수 배열에 이어 붙인다
ConstArrayInfo Compiler::EvalConstArray(const Stmt& decl, int depth, const ScriptContext* script) {
    ConstEvalGuard guard(*this, script);
    currentFile_ = decl.name.file;

    if (decl.cases.size() >= static_cast<size_t>(kMaxConstants)) {
        Fail(decl.name, "상수 배열 길이가 한도를 넘었다");
        return {decl.name.text, StaticType::Int, 0, 0, depth, -1, 0, true};
    }

    if (decl.token.kind == TokenKind::Identifier) {
        if (!decl.typeQualifier.text.empty() && !module_.HasNamespace(decl.typeQualifier.text)) {
            Fail(decl.typeQualifier, std::format("선언하지 않은 네임스페이스다: {}", decl.typeQualifier.text));
            return {decl.name.text, StaticType::Int, 0, 0, depth, -1, 0, true};
        }
        int recIdx = module_.FindRecordIndex(decl.token.text, currentFile_, decl.typeQualifier.text);
        if (recIdx < 0) {
            Fail(decl.token, std::format("선언하지 않은 레코드다: {}", decl.token.text));
            return {decl.name.text, StaticType::Int, 0, 0, depth, -1, 0, true};
        }
        RecordInfo& rec = module_.records[recIdx];
        if (rec.hasError) {
            return {decl.name.text, StaticType::Int, 0, 0, depth, recIdx, 0, true};
        }
        module_.EnsureRecordArrays(recIdx);
        size_t fieldCount = rec.fields.size();
        size_t rowStart = module_.moduleArrays[rec.fieldArrayIndices[0]].elements.size();
        for (const ExprPtr& item : decl.cases) {
            std::vector<Value> row(fieldCount, Value::Nil());
            if (item->kind == ExprKind::RecordInit) {
                row = EvalRecordInitRow(rec, *item);
            } else {
                failed_ = false;
                Type actual = TypeOf(*item);
                if (!failed_ && actual != Type(StaticType::Record, recIdx)) {
                    Fail(item->token, "레코드 초기화 '{ ... }' 가 와야 한다");
                } else if (!failed_) {
                    std::optional<Value> constant = ConstantValue(*item);
                    if (!failed_ && !constant) {
                        Fail(item->token, "상수 배열 요소는 상수여야 한다");
                    } else if (!failed_ && constant) {
                        size_t srcRow = static_cast<size_t>(constant->integer);
                        for (size_t f = 0; f < fieldCount; f++) {
                            row[f] = module_.moduleArrays[rec.fieldArrayIndices[f]].elements[srcRow];
                        }
                    }
                }
                failed_ = false;
            }
            for (size_t f = 0; f < fieldCount; f++) {
                module_.moduleArrays[rec.fieldArrayIndices[f]].elements.push_back(row[f]);
            }
        }
        return {decl.name.text, {StaticType::Record, recIdx}, 0, decl.cases.size(), depth, recIdx, rowStart};
    }

    Type elemType = DeclaredType(decl.token.kind);
    if (elemType.Is(StaticType::Object)) {
        Fail(decl.token, "object 상수 배열은 만들 수 없다");
    }
    std::vector<Value> elems;
    elems.reserve(decl.cases.size());
    for (const ExprPtr& item : decl.cases) {
        failed_ = false;
        Type actual = TypeOf(*item);
        if (!failed_ && !Assignable(actual, elemType)) {
            Fail(item->token, std::format("{} 배열에 넣을 수 없는 값이다: {}", TypeName(elemType),
                                          TypeName(actual)));
        }
        std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*item);
        if (!failed_ && !constant) {
            Fail(item->token, "상수 배열 요소는 상수여야 한다");
        }
        // 오류 난 요소도 기본값으로 자리를 채워 요소 수를 길이와 맞춘다. 이름[i] 접기·LOADELEM 은 길이 안의 첨자가 요소에 있다고 믿는다
        elems.push_back(!failed_ && constant ? ConvertConstant(*constant, elemType) : DefaultConstant(elemType));
    }
    int idx = static_cast<int>(module_.moduleArrays.size());
    module_.moduleArrays.push_back({std::string(decl.name.text), ToValueType(elemType), std::move(elems)});
    return {decl.name.text, elemType, idx, decl.cases.size(), depth, -1, 0};
}

Value Compiler::DefaultConstant(Type type) {
    switch (type.kind) {
        case StaticType::Int: return Value::Int(0);
        case StaticType::Float: return Value::Float(0);
        case StaticType::Bool: return Value::Bool(false);
        case StaticType::String: return Value::String(strings_.Intern(""));
        case StaticType::Object: return Value::Handle(ObjectHandle::Null());
        case StaticType::Vec2: return Value::Vec2(0.0f, 0.0f);
    case StaticType::Vec3: return Value::Vec3(0.0f, 0.0f, 0.0f);
    case StaticType::Vec4: return Value::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    case StaticType::Quat: return Value::Quat(0.0f, 0.0f, 0.0f, 1.0f);
    case StaticType::Color: return Value::Color(0.0f, 0.0f, 0.0f, 1.0f);
        default: return Value::Nil();
    }
}

// ---- 상수 접기 ------------------------------------------------------------------------------------------------

// 식이 컴파일 타임에 값을 아는 상수 식이면 그 값. 리터럴과, 피연산자가 모두 상수인 단항·이항 연산이다.
// 계산은 VM 과 같은 함수(Operations.cpp)로 한다. 실행하면 반드시 실패하는 식(1 / 0)은 여기서 컴파일 오류가 된다
std::optional<Value> Compiler::ConstantValue(const Expr& e) {
    switch (e.kind) {
        case ExprKind::Int: return Value::Int(e.intValue);
        case ExprKind::Float: return Value::Float(e.floatValue);
        // 초 리터럴은 여기서 틱 정수가 된다. 런타임에는 단위가 없다
        case ExprKind::Seconds: {
            double ticks = e.floatValue * static_cast<double>(options_.tickRate);
            if (!std::isfinite(ticks) || ticks < static_cast<double>(std::numeric_limits<int64_t>::min()) ||
                ticks >= static_cast<double>(std::numeric_limits<int64_t>::max())) {
                Fail(e.token, "초 리터럴이 너무 크다");
                return Value::Int(0);
            }
            return Value::Int(std::llround(ticks));
        }
        case ExprKind::String: return Value::String(strings_.Intern(e.stringValue));
        case ExprKind::True: return Value::Bool(true);
        case ExprKind::False: return Value::Bool(false);
        case ExprKind::Nil: return Value::Nil();
        case ExprKind::Name:
            if (const ConstInfo* c = FindConst(e.token.text)) {
                return c->value;
            }
            // 상수 배열 이름은 그 배열을 가리키는 표 참조 값(Module::arrays 의 번호)이다. 접기 옵션과 상관없이 늘 상수다
            if (const ConstArrayInfo* arr = FindConstArray(e.token.text); arr && !arr->invalid) {
                return Value::Int(module_.ArrayRef(*arr));
            }
            return std::nullopt;
        case ExprKind::Unary: {
            if (!options_.foldConstants && !forceFold_) {
                return std::nullopt;
            }
            std::optional<Value> operand = ConstantValue(*e.left);
            if (!operand) {
                return std::nullopt;
            }
            Value result;
            if (std::optional<std::string> error = EvaluateUnary(UnaryOp(e), *operand, result)) {
                Fail(e.token, *error);
            }
            return result;
        }
        case ExprKind::Binary: {
            std::optional<BinaryOp> binary = BinaryOperator(e.token.kind);
            if ((!options_.foldConstants && !forceFold_) || !binary) {
                return std::nullopt;
            }
            std::optional<Value> left = ConstantValue(*e.left);
            if (!left) {
                return std::nullopt;
            }
            std::optional<Value> right = ConstantValue(*e.right);
            if (!right) {
                return std::nullopt;
            }
            // VM 이 할 일을 그대로 한다: 같은 명령을 고르고 같은 쪽을 실수로 바꾼다
            TypedBinary typed = SelectBinary(e.token.kind, TypeOf(*e.left), TypeOf(*e.right));
            Value a = ConvertConstant(*left, typed.leftAs);
            Value b = ConvertConstant(*right, typed.rightAs);
            if (typed.op == Op::Concat) {
                std::string_view lhs = strings_.Get(a.stringId);
                std::string_view rhs = strings_.Get(b.stringId);
                std::string combined;
                combined.reserve(lhs.size() + rhs.size());
                combined.append(lhs);
                combined.append(rhs);
                return Value::String(strings_.Intern(combined));
            }
            Value result;
            if (std::optional<std::string> error =
                    typed.swap ? EvaluateBinary(typed.op, b, a, result) : EvaluateBinary(typed.op, a, b, result)) {
                Fail(e.token, *error);
            }
            return result;
        }
        case ExprKind::Construct: {
            if ((!options_.foldConstants && !forceFold_) || !ConstructArgCountOk(e)) {
                return std::nullopt;
            }
            float c[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            for (size_t i = 0; i < e.args.size(); i++) {
                std::optional<Value> arg = ConstantValue(*e.args[i]);
                if (!arg || !arg->IsNumber()) {
                    return std::nullopt;
                }
                c[i] = static_cast<float>(arg->AsDouble());
            }
            switch (e.token.kind) {
                case TokenKind::KwVec2: return Value::Vec2(c[0], c[1]);
                case TokenKind::KwVec3: return Value::Vec3(c[0], c[1], c[2]);
                case TokenKind::KwVec4: return Value::Vec4(c[0], c[1], c[2], c[3]);
                case TokenKind::KwQuat: return Value::Quat(c[0], c[1], c[2], c[3]);
                case TokenKind::KwColor: return Value::Color(c[0], c[1], c[2], c[3]);
                default: return std::nullopt;
            }
        }
        case ExprKind::Member: {
            if (e.left->kind == ExprKind::Name) {
                if (IsVisibleNamespace(e.left->token.text)) {
                    const std::string_view ns = e.left->token.text;
                    if (const ConstInfo* c = module_.FindGlobalConst(e.token.text, currentFile_, ns)) {
                        return c->value;
                    }
                    if (const ConstArrayInfo* arr = module_.FindGlobalConstArray(e.token.text, currentFile_, ns);
                        arr && !arr->invalid) {
                        return Value::Int(module_.ArrayRef(*arr));
                    }
                    return std::nullopt;
                }
                if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                    if (const int64_t* val = en->FindMember(e.token.text)) {
                        return Value::Int(*val);
                    }
                    return std::nullopt;
                }
                if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                    if (e.token.text == "Length") {
                        return Value::Int(static_cast<int64_t>(arr->length));
                    }
                    return std::nullopt;
                }
            } else if (e.left->kind == ExprKind::Member && e.left->left->kind == ExprKind::Name &&
                       IsVisibleNamespace(e.left->left->token.text)) {
                const std::string_view ns = e.left->left->token.text;
                if (const EnumInfo* en = module_.FindEnum(e.left->token.text, currentFile_, ns)) {
                    if (const int64_t* val = en->FindMember(e.token.text)) {
                        return Value::Int(*val);
                    }
                    return std::nullopt;
                }
                if (const ConstArrayInfo* arr = module_.FindGlobalConstArray(e.left->token.text, currentFile_, ns)) {
                    if (e.token.text == "Length") {
                        return Value::Int(static_cast<int64_t>(arr->length));
                    }
                    return std::nullopt;
                }
            }
            if (!options_.foldConstants && !forceFold_) {
                return std::nullopt;
            }
            std::optional<Value> obj = ConstantValue(*e.left);
            if (!obj) {
                return std::nullopt;
            }
            if (obj->type == ValueType::Int) {
                Type objType = TypeOf(*e.left);
                if (objType.Is(StaticType::Record)) {
                    const RecordInfo& rec = module_.records[objType.index];
                    int fi = rec.FindField(e.token.text);
                    if (fi < 0 || static_cast<size_t>(fi) >= rec.fieldArrayIndices.size()) {
                        return std::nullopt;
                    }
                    const auto& elems = module_.moduleArrays[rec.fieldArrayIndices[fi]].elements;
                    if (obj->integer < 0 || static_cast<size_t>(obj->integer) >= elems.size()) {
                        return std::nullopt;
                    }
                    return elems[static_cast<size_t>(obj->integer)];
                }
                return std::nullopt;
            }
            std::string_view m = e.token.text;
            switch (obj->type) {
                case ValueType::Vec2:
                    if (m == "x") return Value::Float(static_cast<double>(obj->vec2.x));
                    if (m == "y") return Value::Float(static_cast<double>(obj->vec2.y));
                    return std::nullopt;
                case ValueType::Vec3:
                    if (m == "x") return Value::Float(static_cast<double>(obj->vec3.x));
                    if (m == "y") return Value::Float(static_cast<double>(obj->vec3.y));
                    if (m == "z") return Value::Float(static_cast<double>(obj->vec3.z));
                    return std::nullopt;
                case ValueType::Vec4:
                    if (m == "x") return Value::Float(static_cast<double>(obj->vec4.x));
                    if (m == "y") return Value::Float(static_cast<double>(obj->vec4.y));
                    if (m == "z") return Value::Float(static_cast<double>(obj->vec4.z));
                    if (m == "w") return Value::Float(static_cast<double>(obj->vec4.w));
                    return std::nullopt;
                case ValueType::Quat:
                    if (m == "x") return Value::Float(static_cast<double>(obj->quat.x));
                    if (m == "y") return Value::Float(static_cast<double>(obj->quat.y));
                    if (m == "z") return Value::Float(static_cast<double>(obj->quat.z));
                    if (m == "w") return Value::Float(static_cast<double>(obj->quat.w));
                    return std::nullopt;
                case ValueType::Color:
                    if (m == "r") return Value::Float(static_cast<double>(obj->color.r));
                    if (m == "g") return Value::Float(static_cast<double>(obj->color.g));
                    if (m == "b") return Value::Float(static_cast<double>(obj->color.b));
                    if (m == "a") return Value::Float(static_cast<double>(obj->color.a));
                    return std::nullopt;
                default: return std::nullopt;
            }
        }
        case ExprKind::Index: {
            if (!options_.foldConstants && !forceFold_) {
                return std::nullopt;
            }
            const ConstArrayInfo* arr = nullptr;
            if (e.left->kind == ExprKind::Name) {
                arr = FindConstArray(e.left->token.text);
            } else if (e.left->kind == ExprKind::Member && e.left->left->kind == ExprKind::Name &&
                       IsVisibleNamespace(e.left->left->token.text)) {
                arr = module_.FindGlobalConstArray(e.left->token.text, currentFile_, e.left->left->token.text);
            }
            if (arr) {
                if (arr->invalid) {
                    return std::nullopt;
                }
                std::optional<Value> idx = ConstantValue(*e.right);
                if (!idx || idx->type != ValueType::Int || idx->integer < 0 ||
                    static_cast<size_t>(idx->integer) >= arr->length) {
                    return std::nullopt;
                }
                if (arr->recordIndex >= 0) {
                    return Value::Int(static_cast<int64_t>(arr->rowStart + static_cast<size_t>(idx->integer)));
                }
                return module_.moduleArrays[arr->arrayIndex].elements[static_cast<size_t>(idx->integer)];
            }
            return std::nullopt;
        }
        // Seconds(상수 틱) 은 VM 이 할 계산(TOFLOAT 뒤 DIVF)을 그대로 해서 실수 상수 하나로 접는다
        case ExprKind::Call: {
            if ((!options_.foldConstants && !forceFold_) || !IsSecondsCall(e) || e.args.size() != 1) {
                return std::nullopt;
            }
            std::optional<Value> ticks = ConstantValue(*e.args[0]);
            if (!ticks || ticks->type != ValueType::Int) {
                return std::nullopt;
            }
            return Value::Float(static_cast<double>(ticks->integer) / static_cast<double>(options_.tickRate));
        }
        default: return std::nullopt;
    }
}

}  // namespace loom::detail
