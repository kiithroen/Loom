#include "Loom/Disassembler.h"

#include <format>

namespace loom {

std::string Disassemble(const Proto& proto) {
    std::string out = std::format("레지스터 {}, 상수 {}\n", proto.maxRegisters, proto.constants.size());
    for (size_t pc = 0; pc < proto.code.size(); pc++) {
        Instruction i = proto.code[pc];
        Op op = GetOp(i);
        std::string operands;
        std::string comment;
        switch (OpFormatOf(op)) {
            case OpFormat::A: operands = std::format("r{}", GetA(i)); break;
            case OpFormat::AB:
                // LOADBOOL 의 B 는 값이고, CHECK 의 B 는 타입이다. 나머지는 레지스터다
                if (op == Op::LoadBool) {
                    operands = std::format("r{} {}", GetA(i), GetB(i) ? "true" : "false");
                } else if (op == Op::Check) {
                    operands = std::format("r{} {}", GetA(i), TypeName(static_cast<ValueType>(GetB(i))));
                } else {
                    operands = std::format("r{} r{}", GetA(i), GetB(i));
                }
                break;
            case OpFormat::ABC: operands = std::format("r{} r{} r{}", GetA(i), GetB(i), GetC(i)); break;
            case OpFormat::ABx:
                operands = std::format("r{} k{}", GetA(i), GetBx(i));
                comment = "; " + Repr(proto.constants[GetBx(i)]);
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

}  // namespace loom
