#include "Loom/Debug.h"

#include <format>
#include <functional>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/Disassembler.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Vm.h"

namespace loom {
namespace {

void AppendDiagnostics(std::string& out, const std::vector<Diagnostic>& diagnostics) {
    for (const Diagnostic& d : diagnostics) {
        out += std::format("오류 {}:{} {}\n", d.line, d.column, d.message);
    }
}

// 식 문장을 하나씩 읽어 each 에 넘긴다. each 는 out 에 쓰고, 오류가 있었으면 true 를 돌려준다
std::string ForEachExpression(std::string_view source, bool* hadError,
                              const std::function<bool(const Expr&, std::string&)>& each) {
    Parser parser(Lex(source));
    std::string out;
    bool failed = false;
    size_t reported = 0;
    while (!parser.AtEnd()) {
        ExprPtr expr = parser.ExpressionStatement();
        if (expr) {
            failed |= each(*expr, out);
        }
        const std::vector<Diagnostic>& diagnostics = parser.Diagnostics();
        AppendDiagnostics(out, std::vector<Diagnostic>(diagnostics.begin() + reported, diagnostics.end()));
        reported = diagnostics.size();
    }
    if (hadError) {
        *hadError = failed || !parser.Diagnostics().empty();
    }
    return out;
}

}  // namespace

std::string DumpExpressions(std::string_view source, bool* hadError) {
    return ForEachExpression(source, hadError, [](const Expr& expr, std::string& out) {
        out += ToSExpr(expr) + "\n";
        return false;
    });
}

std::string DumpDisassembly(std::string_view source, bool* hadError) {
    StringPool strings;
    return ForEachExpression(source, hadError, [&](const Expr& expr, std::string& out) {
        out += "== " + ToSExpr(expr) + "\n";
        CompileResult compiled = CompileExpression(expr, strings);
        if (!compiled.proto) {
            AppendDiagnostics(out, compiled.diagnostics);
            return true;
        }
        out += Disassemble(*compiled.proto);
        return false;
    });
}

std::string DumpRun(std::string_view source, bool* hadError) {
    StringPool strings;
    return ForEachExpression(source, hadError, [&](const Expr& expr, std::string& out) {
        CompileResult compiled = CompileExpression(expr, strings);
        if (!compiled.proto) {
            AppendDiagnostics(out, compiled.diagnostics);
            return true;
        }
        RunResult result = Execute(*compiled.proto, strings);
        if (!result.ok) {
            AppendDiagnostics(out, {result.error});
            return true;
        }
        out += std::format("{} {}\n", TypeName(result.value.type), Repr(result.value));
        return false;
    });
}

}  // namespace loom
