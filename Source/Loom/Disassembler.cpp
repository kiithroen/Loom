#include "Loom/Disassembler.h"

#include <format>

namespace loom {
namespace {

std::string DisassembleProto(const Proto& proto, const Module& module) {
    std::string out = std::format("레지스터 {}, 상수 {}\n", proto.maxRegisters, proto.constants.size());
    for (size_t pc = 0; pc < proto.code.size(); pc++) {
        Instruction i = proto.code[pc];
        Op op = GetOp(i);
        std::string operands;
        std::string comment;
        switch (OpFormatOf(op)) {
            case OpFormat::None: break;
            case OpFormat::A: operands = std::format("r{}", GetA(i)); break;
            case OpFormat::AB:
                // LOADBOOL 의 B 는 값이다. 나머지는 레지스터다
                if (op == Op::LoadBool) {
                    operands = std::format("r{} {}", GetA(i), GetB(i) ? "true" : "false");
                } else {
                    operands = std::format("r{} r{}", GetA(i), GetB(i));
                }
                break;
            case OpFormat::ABC:
                // CALLHOST 의 B 는 인자 수, C 는 호스트 함수 번호다
                if (op == Op::CallHost) {
                    operands = std::format("r{} {} h{}", GetA(i), GetB(i), GetC(i));
                    comment = "; " + module.hostNames[GetC(i)];
                } else {
                    operands = std::format("r{} r{} r{}", GetA(i), GetB(i), GetC(i));
                }
                break;
            case OpFormat::ABx:
                // CALL 의 Bx 는 상수가 아니라 함수 번호다. TRACK 의 A 는 넘기는 변수 수, Bx 는 트랙 블록의 함수 번호다
                if (op == Op::Track) {
                    operands = std::format("{} f{}", GetA(i), GetBx(i));
                    comment = "; 트랙 " + module.functions[GetBx(i)]->name;
                } else if (op == Op::Call) {
                    operands = std::format("r{} f{}", GetA(i), GetBx(i));
                    comment = "; " + module.functions[GetBx(i)]->name;
                } else {
                    operands = std::format("r{} k{}", GetA(i), GetBx(i));
                    comment = "; " + Repr(proto.constants[GetBx(i)]);
                }
                break;
            // 점프는 거리 대신 도착할 명령 번호를 보인다. 거리는 다음 명령에서부터 잰다
            case OpFormat::AsBx:
                operands = std::format("r{} -> {:04}", GetA(i), static_cast<int>(pc) + 1 + GetSBx(i));
                break;
            case OpFormat::sBx: operands = std::format("-> {:04}", static_cast<int>(pc) + 1 + GetSBx(i)); break;
        }
        std::string position = std::format("{}:{}", proto.positions[pc].line, proto.positions[pc].column);
        std::string line = std::format("{:04}  {:<6} {:<9} {:<12}{}", pc, position, OpName(op), operands, comment);
        // 주석이 없으면 줄 끝 공백을 남기지 않는다
        line.erase(line.find_last_not_of(' ') + 1);
        out += line + "\n";
    }
    return out;
}

}  // namespace

std::string Disassemble(const Module& module) {
    // main 은 머리줄 없이, 함수는 "== 함수 이름(인자 n)" 머리줄 뒤에 찍는다
    std::string out = DisassembleProto(*module.functions[0], module);
    for (size_t f = 1; f < module.functions.size(); f++) {
        const Proto& proto = *module.functions[f];
        if (proto.track) {
            out += std::format("== 트랙 f{} {}(받은 변수 {})\n", f, proto.name, proto.numParams);
        } else {
            out += std::format("== 함수 f{} {}(인자 {})\n", f, proto.name, proto.numParams);
        }
        out += DisassembleProto(proto, module);
    }
    return out;
}

}  // namespace loom
