#include "Loom/Disassembler.h"

#include <format>

namespace loom {
namespace {

std::string DisassembleProto(const Proto& proto, const Module& module, const StringPool& strings) {
    std::string out = std::format("레지스터 {}, 상수 {}\n", proto.maxRegisters, proto.constants.size());
    for (size_t pc = 0; pc < proto.code.size(); pc++) {
        Instruction i = proto.code[pc];
        Op op = GetOp(i);
        std::string operands;
        std::string comment;
        switch (OpFormatOf(op)) {
            case OpFormat::None: break;
            case OpFormat::A:
                // UNDEFER 의 A 는 레지스터가 아니라 돌릴 defer 수다
                operands = op == Op::Undefer ? std::format("{}", GetA(i)) : std::format("r{}", GetA(i));
                break;
            case OpFormat::AB:
                // LOADBOOL 의 B 는 값이고, GETF·SETF 는 필드 번호와 레지스터다. 나머지는 레지스터다
                if (op == Op::GetF) {
                    operands = std::format("r{} {}", GetA(i), GetB(i));
                    comment = "; " + module.scripts[proto.script].fields[GetB(i)].name;
                } else if (op == Op::SetF) {
                    operands = std::format("{} r{}", GetA(i), GetB(i));
                    comment = "; " + module.scripts[proto.script].fields[GetA(i)].name;
                } else if (op == Op::LoadBool) {
                    operands = std::format("r{} {}", GetA(i), GetB(i) ? "true" : "false");
                } else {
                    operands = std::format("r{} r{}", GetA(i), GetB(i));
                }
                break;
            case OpFormat::ABC:
                operands = std::format("r{} r{} r{}", GetA(i), GetB(i), GetC(i));
                break;
            case OpFormat::ABx:
                // CALL 의 Bx 는 상수가 아니라 함수 번호다. TRACK·WATCH 의 A 는 넘기는 변수 수, Bx 는 트랙 블록·조건의 함수 번호다
                if (op == Op::CallHost) {
                    operands = std::format("r{} h{}", GetA(i), GetBx(i));
                    comment = "; " + module.hostNames[GetBx(i)];
                } else if (op == Op::CallHostV) {
                    int argc = static_cast<int>(proto.code[pc + 1]);
                    operands = std::format("r{} {} h{}", GetA(i), argc, GetBx(i));
                    comment = "; " + module.hostNames[GetBx(i)];
                } else if (op == Op::Go) {
                    operands = std::format("{}", GetBx(i));
                    comment = "; " + module.scripts[proto.script].states[GetBx(i)].name;
                } else if (op == Op::IsState) {
                    operands = std::format("r{} {}", GetA(i), GetBx(i));
                    comment = "; " + module.scripts[proto.script].states[GetBx(i)].name;
                } else if (op == Op::LoadElem) {
                    operands = std::format("r{} a{}", GetA(i), GetBx(i));
                    comment = "; " + module.arrays[GetBx(i)].name;
                } else if (op == Op::CheckBounds) {
                    operands = std::format("r{} {}", GetA(i), GetBx(i));
                } else if (op == Op::Emit || op == Op::WaitSignal) {
                    operands = std::format("{}", GetBx(i));
                    comment = "; " + module.scripts[proto.script].signals[GetBx(i)];
                } else if (op == Op::Track) {
                    operands = std::format("{} f{}", GetA(i), GetBx(i));
                    comment = "; 트랙 " + module.functions[GetBx(i)]->name;
                } else if (op == Op::Watch) {
                    operands = std::format("{} f{}", GetA(i), GetBx(i));
                    comment = "; 조건 " + module.functions[GetBx(i)]->name;
                } else if (op == Op::Defer) {
                    operands = std::format("{} f{}", GetA(i), GetBx(i));
                    comment = "; defer " + module.functions[GetBx(i)]->name;
                } else if (op == Op::Call) {
                    operands = std::format("r{} f{}", GetA(i), GetBx(i));
                    comment = "; " + module.functions[GetBx(i)]->name;
                } else {
                    operands = std::format("r{} k{}", GetA(i), GetBx(i));
                    comment = "; " + Repr(proto.constants[GetBx(i)], strings);
                }
                break;
            // 점프는 거리 대신 도착할 명령 번호를 보인다. 거리는 다음 명령에서부터 잰다
            case OpFormat::AsBx:
                operands = std::format("r{} -> {:04}", GetA(i), static_cast<int>(pc) + 1 + GetSBx(i));
                break;
            case OpFormat::sBx: operands = std::format("-> {:04}", static_cast<int>(pc) + 1 + GetSBx(i)); break;
        }
        const SourcePos& pos = proto.positions[pc];
        std::string position = (module.files.size() > 1 && pos.file >= 0 && pos.file < static_cast<int>(module.files.size()))
                                   ? std::format("{}:{}:{}", module.files[pos.file], pos.line, pos.column)
                                   : std::format("{}:{}", pos.line, pos.column);
        std::string line = std::format("{:04}  {:<6} {:<9} {:<12}{}", pc, position, OpName(op), operands, comment);
        // 주석이 없으면 줄 끝 공백을 남기지 않는다
        line.erase(line.find_last_not_of(' ') + 1);
        out += line + "\n";
        if (op == Op::CallHostV) {
            pc++;
        }
    }
    return out;
}

}  // namespace

std::string Disassemble(const Module& module, const StringPool& strings) {
    // main 은 머리줄 없이, 함수는 "== 함수 이름(인자 n)" 머리줄 뒤에 찍는다
    std::string out = DisassembleProto(*module.functions[0], module, strings);
    for (size_t f = 1; f < module.functions.size(); f++) {
        const Proto& proto = *module.functions[f];
        switch (proto.kind) {
            case ProtoKind::Track:
                out += std::format("== 트랙 f{} {}(받은 변수 {})\n", f, proto.name, proto.numParams);
                break;
            case ProtoKind::Handler: out += std::format("== 핸들러 f{} {}\n", f, proto.name); break;
            case ProtoKind::Condition:
                out += std::format("== 조건 f{} {}(받은 변수 {})\n", f, proto.name, proto.numParams);
                break;
            case ProtoKind::Defer:
                out += std::format("== defer f{} {}(받은 변수 {})\n", f, proto.name, proto.numParams);
                break;
            case ProtoKind::Function:
                out += std::format("== 함수 f{} {}(인자 {})\n", f, proto.name, proto.numParams);
                break;
        }
        out += DisassembleProto(proto, module, strings);
    }
    // 스크립트: 필드와 초기값, 상태와 핸들러의 함수 번호
    for (const ScriptInfo& script : module.scripts) {
        out += std::format("== 스크립트 {}\n", script.name);
        for (size_t i = 0; i < script.fields.size(); i++) {
            const FieldInfo& field = script.fields[i];
            out += std::format("필드 {} {} {} = {}\n", i, TypeName(field.type), field.name, Repr(field.initial, strings));
        }
        for (size_t i = 0; i < script.signals.size(); i++) {
            out += std::format("시그널 {} {}\n", i, script.signals[i]);
        }
        for (size_t i = 0; i < script.events.size(); i++) {
            // enum 인자는 int 대신 enum 타입 이름을 보인다
            const EventInfo& event = script.events[i];
            std::string params;
            for (size_t p = 0; p < event.params.size(); p++) {
                const bool isEnum = p < event.paramEnums.size() && !event.paramEnums[p].empty();
                params += (params.empty() ? "" : ", ") + (isEnum ? event.paramEnums[p] : std::string(TypeName(event.params[p])));
            }
            out += std::format("이벤트 {} {}({})\n", i, event.name, params);
        }
        auto handler = [](int index) { return index < 0 ? std::string("-") : std::format("f{}", index); };
        auto onList = [&](const StateInfo& state) {
            std::string on;
            for (size_t e = 0; e < state.on.size(); e++) {
                if (state.on[e] >= 0) {
                    on += std::format(" on {} {}", script.events[e].name, handler(state.on[e]));
                } else if (state.on[e] == kIgnoredHandler) {
                    on += std::format(" ignore {}", script.events[e].name);
                }
            }
            return on;
        };
        // 모든 상태에 붙는 핸들러는 있을 때만 찍는다
        if (script.any.update >= 0 || onList(script.any) != "") {
            out += std::format("모든 상태 update {}{}\n", handler(script.any.update), onList(script.any));
        }
        for (size_t i = 0; i < script.states.size(); i++) {
            const StateInfo& state = script.states[i];
            std::string on = onList(state);
            out += std::format("상태 {} {}{} enter {} exit {} update {}{}\n", i, state.name,
                               static_cast<int>(i) == script.initial ? " (initial)" : "", handler(state.enter),
                               handler(state.exit), handler(state.update), on);
        }
    }
    if (!module.arrays.empty()) {
        out += "== 상수 배열\n";
        for (size_t i = 0; i < module.arrays.size(); i++) {
            const ConstArray& arr = module.arrays[i];
            std::string elems;
            for (size_t j = 0; j < arr.elements.size(); j++) {
                if (j > 0) elems += ", ";
                elems += Repr(arr.elements[j], strings);
            }
            out += std::format("a{} {} {}[{}] = {{{}}}\n", i, TypeName(arr.elementType), arr.name,
                               arr.elements.size(), elems);
        }
    }
    return out;
}

}  // namespace loom
