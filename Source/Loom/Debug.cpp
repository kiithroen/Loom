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
std::unique_ptr<Module> Build(std::string_view source, StringPool& strings, std::string& out,
                             const CompileOptions& options) {
    bool ok = false;
    std::vector<StmtPtr> program = ParseAll(source, out, ok);
    if (!ok) {
        return nullptr;
    }
    CompileResult compiled = CompileProgram(program, strings, options);
    for (const Diagnostic& d : compiled.diagnostics) {
        AppendDiagnostic(out, d);
    }
    return std::move(compiled.module);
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

std::string DumpDisassembly(std::string_view source, bool* hadError, const CompileOptions& options) {
    StringPool strings;
    std::string out;
    std::unique_ptr<Module> module = Build(source, strings, out, options);
    if (module) {
        out += Disassemble(*module);
    }
    if (hadError) {
        *hadError = !module;
    }
    return out;
}

std::string DumpRun(std::string_view source, bool* hadError, const CompileOptions& options) {
    StringPool strings;
    std::string out;
    std::unique_ptr<Module> module = Build(source, strings, out, options);
    bool failed = !module;
    if (module) {
        RunResult result = Execute(*module, [&](const Value& value) {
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

namespace loom {

std::string ForEachCase(std::string_view source, const std::function<std::string(const std::string&)>& dump) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < source.size()) {
        size_t end = source.find('\n', start);
        if (end == std::string_view::npos) {
            end = source.size();
        }
        std::string line(source.substr(start, end - start));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
        start = end + 1;
    }
    std::vector<size_t> separators;
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i] == "---") {
            separators.push_back(i);
        }
    }
    if (separators.empty()) {
        return dump(std::string(source));
    }
    separators.push_back(lines.size());
    std::string out;
    size_t begin = 0;
    for (size_t end : separators) {
        std::string text;
        for (size_t i = 0; i < lines.size(); i++) {
            text += (i >= begin && i < end ? lines[i] : std::string()) + "\n";
        }
        if (begin > 0) {
            out += "---\n";
        }
        out += dump(text);
        begin = end + 1;
    }
    return out;
}

}  // namespace loom
