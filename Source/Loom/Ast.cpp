#include "Loom/Ast.h"

#include <format>

namespace loom {
namespace {

// 실수는 정수처럼 보이면 .0 을 붙인다. 1.0 이 1 로 찍히면 Int 와 구분이 안 된다
std::string FormatFloat(double value) {
    std::string text = std::format("{}", value);
    if (text.find_first_of(".eEn") == std::string::npos) {
        text += ".0";
    }
    return text;
}

// 문자열 값을 다시 이스케이프해 따옴표로 감싼다. 한 줄에 찍히고, 파서가 푼 값이 맞는지 보인다
std::string Quote(const std::string& value) {
    std::string out = "\"";
    for (char c : value) {
        switch (c) {
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            default: out += c; break;
        }
    }
    return out + "\"";
}

void Write(const Expr& e, std::string& out) {
    switch (e.kind) {
        case ExprKind::Int: out += std::to_string(e.intValue); return;
        case ExprKind::Float: out += FormatFloat(e.floatValue); return;
        case ExprKind::Seconds: out += std::format("{}s", e.floatValue); return;
        case ExprKind::String: out += Quote(e.stringValue); return;
        case ExprKind::True: out += "true"; return;
        case ExprKind::False: out += "false"; return;
        case ExprKind::Nil: out += "nil"; return;
        case ExprKind::Self: out += "self"; return;
        case ExprKind::Name: out += e.token.text; return;
        case ExprKind::Unary:
            out += "(";
            out += e.token.text;
            out += " ";
            Write(*e.left, out);
            out += ")";
            return;
        case ExprKind::Binary:
            out += "(";
            out += e.token.text;
            out += " ";
            Write(*e.left, out);
            out += " ";
            Write(*e.right, out);
            out += ")";
            return;
        case ExprKind::Ternary:
            out += "(? ";
            Write(*e.left, out);
            out += " ";
            Write(*e.right, out);
            out += " ";
            Write(*e.third, out);
            out += ")";
            return;
        case ExprKind::Call:
            out += "(call ";
            Write(*e.left, out);
            for (const ExprPtr& arg : e.args) {
                out += " ";
                Write(*arg, out);
            }
            out += ")";
            return;
        case ExprKind::Member:
            out += "(. ";
            Write(*e.left, out);
            out += " ";
            out += e.token.text;
            out += ")";
            return;
        case ExprKind::Index:
            out += "([] ";
            Write(*e.left, out);
            out += " ";
            Write(*e.right, out);
            out += ")";
            return;
    }
}

}  // namespace

std::string ToSExpr(const Expr& expr) {
    std::string out;
    Write(expr, out);
    return out;
}

}  // namespace loom
