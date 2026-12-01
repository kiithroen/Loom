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

void WriteStmt(const Stmt& s, std::string& out, int indent) {
    switch (s.kind) {
        case StmtKind::Expr: Write(*s.value, out); return;
        case StmtKind::Var:
            out += "(";
            out += s.token.text;
            out += " ";
            out += s.name.text;
            if (s.value) {
                out += " ";
                Write(*s.value, out);
            }
            out += ")";
            return;
        case StmtKind::Assign:
            out += "(";
            out += s.token.text;
            out += " ";
            Write(*s.target, out);
            out += " ";
            Write(*s.value, out);
            out += ")";
            return;
        case StmtKind::Increment:
            out += "(";
            out += s.token.text;
            out += " ";
            Write(*s.target, out);
            out += ")";
            return;
        case StmtKind::Return:
            out += "(return";
            if (s.value) {
                out += " ";
                Write(*s.value, out);
            }
            out += ")";
            return;
        case StmtKind::Block:
            out += "(block";
            for (const StmtPtr& child : s.body) {
                out += "\n" + std::string(indent + 2, ' ');
                WriteStmt(*child, out, indent + 2);
            }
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

std::string ToSExpr(const Stmt& stmt) {
    std::string out;
    WriteStmt(stmt, out, 0);
    return out;
}

}  // namespace loom
