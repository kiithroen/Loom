#include "Loom/Debug.h"

#include <format>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/Disassembler.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Vm.h"

namespace loom {
namespace {

void AppendDiagnostic(std::string& out, const Diagnostic& d) {
    out += std::format("오류 {}:{} {}\n", d.line, d.column, d.message);
}

// 프로그램을 끝까지 읽는다. 파싱 오류는 out 에 찍고 ok 를 false 로 둔다
std::vector<StmtPtr> ParseAll(std::string_view source, std::string& out, bool& ok) {
    Parser parser(Lex(source));
    std::vector<StmtPtr> program = parser.Program();
    for (const Diagnostic& d : parser.Diagnostics()) {
        AppendDiagnostic(out, d);
    }
    ok = parser.Diagnostics().empty();
    return program;
}

// 파싱하고 컴파일한다. 오류면 out 에 찍고 nullptr
std::unique_ptr<Proto> Build(std::string_view source, StringPool& strings, std::string& out) {
    bool ok = false;
    std::vector<StmtPtr> program = ParseAll(source, out, ok);
    if (!ok) {
        return nullptr;
    }
    CompileResult compiled = CompileProgram(program, strings);
    for (const Diagnostic& d : compiled.diagnostics) {
        AppendDiagnostic(out, d);
    }
    return std::move(compiled.proto);
}

}  // namespace

std::string DumpAst(std::string_view source, bool* hadError) {
    // 문장 하나를 읽을 때마다 찍어서 오류가 난 자리 사이사이에 보이게 한다
    Parser parser(Lex(source));
    std::string out;
    size_t reported = 0;
    while (!parser.AtEnd()) {
        if (StmtPtr stmt = parser.TopLevelStatement()) {
            out += ToSExpr(*stmt) + "\n";
        }
        const std::vector<Diagnostic>& diagnostics = parser.Diagnostics();
        for (; reported < diagnostics.size(); reported++) {
            AppendDiagnostic(out, diagnostics[reported]);
        }
    }
    if (hadError) {
        *hadError = !parser.Diagnostics().empty();
    }
    return out;
}

std::string DumpDisassembly(std::string_view source, bool* hadError) {
    StringPool strings;
    std::string out;
    std::unique_ptr<Proto> proto = Build(source, strings, out);
    if (proto) {
        out += Disassemble(*proto);
    }
    if (hadError) {
        *hadError = !proto;
    }
    return out;
}

std::string DumpRun(std::string_view source, bool* hadError) {
    StringPool strings;
    std::string out;
    std::unique_ptr<Proto> proto = Build(source, strings, out);
    bool failed = !proto;
    if (proto) {
        RunResult result = Execute(*proto, [&](const Value& value) {
            out += std::format("{} {}\n", TypeName(value.type), Repr(value));
        });
        if (!result.ok) {
            AppendDiagnostic(out, result.error);
            failed = true;
        } else if (result.value.type != ValueType::Nil) {
            out += std::format("반환 {} {}\n", TypeName(result.value.type), Repr(result.value));
        }
    }
    if (hadError) {
        *hadError = failed;
    }
    return out;
}

}  // namespace loom
