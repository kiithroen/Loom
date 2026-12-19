#include "Loom/Ast.h"

#include <format>

#include "Loom/Value.h"

namespace loom {
namespace {

// 테스트 골든 출력과 비교하기 위한 S-식 형태 AST 덤프 유틸리티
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
        case ExprKind::IsState:
            out += e.intValue ? "(state == " : "(state != ";
            out += e.token.text;
            out += ")";
            return;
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
        case ExprKind::Wait:
            out += "(wait-until ";
            if (e.left) {
                Write(*e.left, out);
                out += " ";
            }
            Write(*e.right, out);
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
        case ExprKind::Construct:
            out += "(";
            out += e.token.text;
            for (const ExprPtr& arg : e.args) {
                out += " ";
                Write(*arg, out);
            }
            out += ")";
            return;
        case ExprKind::RecordInit:
            out += "(init";
            for (size_t i = 0; i < e.args.size(); i++) {
                out += " ";
                if (i < e.fieldNames.size()) {
                    out += "(";
                    out += e.fieldNames[i].text;
                    out += " ";
                    Write(*e.args[i], out);
                    out += ")";
                } else {
                    Write(*e.args[i], out);
                }
            }
            out += ")";
            return;
    }
}

void WriteStmt(const Stmt& s, std::string& out, int indent, bool scriptMember = false);

// 선언 앞에 찍는 수식어. 맨 바깥 선언은 기본이 전역이라 private 만, 스크립트 멤버는 기본이 private 라 public·override 만 찍는다
std::string_view Modifier(const Stmt& s, bool scriptMember) {
    if (s.isOverride) {
        return "override ";
    }
    if (scriptMember) {
        return s.isPrivate ? "" : "public ";
    }
    return s.isPrivate ? "private " : "";
}

// 안쪽 문장을 줄을 바꿔 들여 쓴다. 없으면 _
void WriteChild(const Stmt* child, std::string& out, int indent) {
    out += "\n" + std::string(indent + 2, ' ');
    if (child) {
        WriteStmt(*child, out, indent + 2);
    } else {
        out += "_";
    }
}

void WriteStmt(const Stmt& s, std::string& out, int indent, bool scriptMember) {
    switch (s.kind) {
        case StmtKind::Expr: Write(*s.value, out); return;
        case StmtKind::Var:
            out += "(";
            out += Modifier(s, scriptMember);
            if (!s.typeQualifier.text.empty()) {
                out += s.typeQualifier.text;
                out += ".";
            }
            out += s.token.text;
            out += s.arrayType ? "[] " : " ";
            out += s.name.text;
            if (s.value) {
                out += " ";
                Write(*s.value, out);
            }
            out += ")";
            return;
        case StmtKind::Const:
            out += "(";
            out += Modifier(s, scriptMember);
            out += "const ";
            if (!s.typeQualifier.text.empty()) {
                out += s.typeQualifier.text;
                out += ".";
            }
            out += s.token.text;
            out += " ";
            out += s.name.text;
            out += " ";
            Write(*s.value, out);
            out += ")";
            return;
        case StmtKind::ConstArray:
            out += "(";
            out += Modifier(s, scriptMember);
            out += "const-array ";
            if (!s.typeQualifier.text.empty()) {
                out += s.typeQualifier.text;
                out += ".";
            }
            out += s.token.text;
            out += " ";
            out += s.name.text;
            for (const ExprPtr& elem : s.cases) {
                out += " ";
                Write(*elem, out);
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
        case StmtKind::Watch:
            out += "(watch ";
            Write(*s.value, out);
            WriteChild(s.branch.get(), out, indent);
            if (s.elseBranch) {
                WriteChild(s.elseBranch.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::Track:
            out += "(track";
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::Wait:
            out += "(wait ";
            Write(*s.value, out);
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
                WriteChild(child.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::If:
            out += "(if ";
            Write(*s.value, out);
            WriteChild(s.branch.get(), out, indent);
            if (s.elseBranch) {
                WriteChild(s.elseBranch.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::While:
            out += "(while ";
            Write(*s.value, out);
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::For:
            // (for 조건 처음 매번끝 몸통). 빈 자리는 _
            out += "(for ";
            if (s.value) {
                Write(*s.value, out);
            } else {
                out += "_";
            }
            WriteChild(s.init.get(), out, indent);
            WriteChild(s.step.get(), out, indent);
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::Switch:
            out += "(switch ";
            Write(*s.value, out);
            for (const StmtPtr& child : s.body) {
                WriteChild(child.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::Case:
            out += "(case";
            for (const ExprPtr& label : s.cases) {
                out += " ";
                if (label) {
                    Write(*label, out);
                } else {
                    out += "default";
                }
            }
            for (const StmtPtr& child : s.body) {
                WriteChild(child.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::Function:
            // (func 반환타입 이름 (타입 인자) …) 다음 줄에 몸통
            out += "(";
            out += Modifier(s, scriptMember);
            out += "func ";
            if (!s.typeQualifier.text.empty()) {
                out += s.typeQualifier.text;
                out += ".";
            }
            out += s.token.text;
            out += s.arrayType ? "[] " : " ";
            out += s.name.text;
            for (const Param& param : s.params) {
                out += " (";
                if (!param.typeQualifier.text.empty()) {
                    out += param.typeQualifier.text;
                    out += ".";
                }
                out += param.type.text;
                out += param.array ? "[] " : " ";
                out += param.name.text;
                out += ")";
            }
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::Enum:
            out.append(indent, ' ');
            out += "(";
            if (s.isPrivate) out += "private ";
            out += "enum " + std::string(s.name.text);
            for (const StmtPtr& member : s.body) {
                out += " (" + std::string(member->name.text);
                if (member->value) {
                    out += " " + ToSExpr(*member->value);
                }
                out += ")";
            }
            out += ")";
            return;
        case StmtKind::Record:
            out += "(";
            if (s.isPrivate) out += "private ";
            out += "record ";
            out += s.name.text;
            for (const Param& field : s.params) {
                out += " (";
                if (!field.typeQualifier.text.empty()) {
                    out += field.typeQualifier.text;
                    out += ".";
                }
                out += field.type.text;
                out += " ";
                out += field.name.text;
                out += ")";
            }
            out += ")";
            return;
        case StmtKind::Script:
            out += "(";
            if (s.isPrivate) out += "private ";
            out += "script ";
            out += s.name.text;
            if (!s.base.text.empty()) {
                out += " : ";
                if (!s.baseQualifier.text.empty()) {
                    out += s.baseQualifier.text;
                    out += ".";
                }
                out += s.base.text;
            }
            for (const StmtPtr& child : s.body) {
                out += "\n" + std::string(indent + 2, ' ');
                WriteStmt(*child, out, indent + 2, true);
            }
            out += ")";
            return;
        case StmtKind::Namespace:
            out += "(namespace ";
            out += s.name.text;
            out += ")";
            return;
        case StmtKind::State:
            out += s.isOverride ? "(override state " : "(state ";
            out += s.name.text;
            if (s.token.kind == TokenKind::KwInitial) {
                out += " initial";
            }
            for (const StmtPtr& handler : s.body) {
                WriteChild(handler.get(), out, indent);
            }
            out += ")";
            return;
        case StmtKind::Handler:
            out += s.isOverride ? "(override " : "(";
            out += s.token.text;
            if (s.token.kind == TokenKind::KwOn) {
                out += " ";
                out += s.name.text;
                for (const Param& param : s.params) {
                    out += " (";
                    out += param.type.text;
                    out += param.array ? "[] " : " ";
                    out += param.name.text;
                    out += ")";
                }
            }
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::Defer:
            out += "(defer";
            WriteChild(s.branch.get(), out, indent);
            out += ")";
            return;
        case StmtKind::Ignore:
            out += "(ignore";
            for (const Token& name : s.names) {
                out += " ";
                out += name.text;
            }
            out += ")";
            return;
        case StmtKind::Signal:
        case StmtKind::Emit:
            out += "(";
            out += Modifier(s, scriptMember);
            out += s.token.text;
            out += " ";
            out += s.name.text;
            out += ")";
            return;
        case StmtKind::Go:
            out += "(go ";
            out += s.name.text;
            out += ")";
            return;
        case StmtKind::Break: out += "(break)"; return;
        case StmtKind::Continue: out += "(continue)"; return;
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
