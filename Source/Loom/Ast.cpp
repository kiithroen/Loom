#include "Loom/Ast.h"

#include <format>

#include "Loom/Value.h"

namespace loom {
namespace {

void Write(const Expr& e, std::string& out) {
    switch (e.kind) {
        case ExprKind::Int: out += std::to_string(e.intValue); return;
        case ExprKind::Float: out += FormatFloat(e.floatValue); return;
        case ExprKind::Seconds: out += std::format("{}s", e.floatValue); return;
        case ExprKind::String: out += QuoteString(e.stringValue); return;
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
