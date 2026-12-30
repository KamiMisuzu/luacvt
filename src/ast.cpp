#include "luacvt/ast.hpp"

#include <sstream>

namespace luacvt {

ExprPtr Expr::make(ExprKind kind, SourceLoc loc) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    expr->loc = loc;
    return expr;
}

StmtPtr Stmt::make(StmtKind kind, SourceLoc loc) {
    auto stmt = std::make_unique<Stmt>();
    stmt->kind = kind;
    stmt->loc = loc;
    return stmt;
}

const char* unary_op_name(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "-";
        case UnaryOp::Not: return "not";
        case UnaryOp::Len: return "#";
        case UnaryOp::BNot: return "~";
    }
    return "?";
}

const char* binary_op_name(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::IDiv: return "//";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Pow: return "^";
        case BinaryOp::Concat: return "..";
        case BinaryOp::Band: return "&";
        case BinaryOp::Bor: return "|";
        case BinaryOp::Bxor: return "~";
        case BinaryOp::Shl: return "<<";
        case BinaryOp::Shr: return ">>";
        case BinaryOp::Eq: return "==";
        case BinaryOp::Ne: return "~=";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Ge: return ">=";
        case BinaryOp::And: return "and";
        case BinaryOp::Or: return "or";
    }
    return "?";
}

ExprPtr clone_expr(const Expr& expr) {
    auto out = Expr::make(expr.kind, expr.loc);
    out->binding = expr.binding;
    out->local_index = expr.local_index;
    out->upvalue_index = expr.upvalue_index;
    out->method_call = expr.method_call;
    out->infer = expr.infer;
    out->bool_value = expr.bool_value;
    out->integer_value = expr.integer_value;
    out->number_value = expr.number_value;
    out->text = expr.text;
    out->unary_op = expr.unary_op;
    out->binary_op = expr.binary_op;
    if (expr.left) out->left = clone_expr(*expr.left);
    if (expr.right) out->right = clone_expr(*expr.right);
    if (expr.callee) out->callee = clone_expr(*expr.callee);
    if (expr.object) out->object = clone_expr(*expr.object);
    if (expr.key) out->key = clone_expr(*expr.key);
    for (const auto& arg : expr.args) out->args.push_back(clone_expr(*arg));
    for (const auto& field : expr.fields) {
        TableField copy;
        if (field.key) copy.key = clone_expr(*field.key);
        copy.value = clone_expr(*field.value);
        out->fields.push_back(std::move(copy));
    }
    return out;
}

namespace {

void indent(std::ostringstream& out, int n) {
    for (int i = 0; i < n; ++i) out << "  ";
}

void dump_expr(std::ostringstream& out, const Expr& expr, int level);
void dump_block(std::ostringstream& out, const Block& block, int level);
void dump_stmt(std::ostringstream& out, const Stmt& stmt, int level);

void dump_function(std::ostringstream& out, const FunctionBody& fn, int level) {
    indent(out, level);
    out << "function " << (fn.name.empty() ? "<anonymous>" : fn.name) << "(";
    for (size_t i = 0; i < fn.params.size(); ++i) {
        if (i) out << ", ";
        out << fn.params[i];
    }
    out << ")\n";
    if (fn.body) dump_block(out, *fn.body, level + 1);
}

void dump_expr(std::ostringstream& out, const Expr& expr, int level) {
    indent(out, level);
    switch (expr.kind) {
        case ExprKind::Nil: out << "nil\n"; break;
        case ExprKind::Bool: out << (expr.bool_value ? "true" : "false") << "\n"; break;
        case ExprKind::Integer: out << expr.integer_value << "\n"; break;
        case ExprKind::Float: out << expr.number_value << "\n"; break;
        case ExprKind::Vararg: out << "...\n"; break;
        case ExprKind::String: out << "\"" << expr.text << "\"\n"; break;
        case ExprKind::Name:
            out << expr.text;
            if (expr.binding == BindingKind::Local) out << "  [local]";
            if (expr.binding == BindingKind::Upvalue) out << "  [upvalue]";
            if (expr.binding == BindingKind::Global) out << "  [global]";
            out << "\n";
            break;
        case ExprKind::Unary:
            out << "unary " << unary_op_name(expr.unary_op) << "\n";
            dump_expr(out, *expr.left, level + 1);
            break;
        case ExprKind::Binary:
            out << "binary " << binary_op_name(expr.binary_op) << "\n";
            dump_expr(out, *expr.left, level + 1);
            dump_expr(out, *expr.right, level + 1);
            break;
        case ExprKind::Call:
            if (expr.method_call) {
                out << "method-call " << expr.text << "\n";
                dump_expr(out, *expr.object, level + 1);
            } else {
                out << "call\n";
                dump_expr(out, *expr.callee, level + 1);
            }
            for (const auto& arg : expr.args) dump_expr(out, *arg, level + 1);
            break;
        case ExprKind::Index:
            out << "index\n";
            dump_expr(out, *expr.object, level + 1);
            dump_expr(out, *expr.key, level + 1);
            break;
        case ExprKind::Table:
            out << "table\n";
            for (const auto& field : expr.fields) {
                if (field.key) dump_expr(out, *field.key, level + 1);
                dump_expr(out, *field.value, level + 1);
            }
            break;
        case ExprKind::Function:
            out << "function-expr\n";
            dump_function(out, *expr.function, level + 1);
            break;
    }
}

void dump_stmt(std::ostringstream& out, const Stmt& stmt, int level) {
    indent(out, level);
    switch (stmt.kind) {
        case StmtKind::Local:
            out << "local";
            for (const auto& name : stmt.names) out << " " << name;
            out << "\n";
            for (const auto& value : stmt.values) dump_expr(out, *value, level + 1);
            break;
        case StmtKind::Assign:
            out << "assign\n";
            for (const auto& target : stmt.targets) dump_expr(out, *target, level + 1);
            for (const auto& value : stmt.values) dump_expr(out, *value, level + 1);
            break;
        case StmtKind::Call:
            out << "call-stmt\n";
            dump_expr(out, *stmt.expr, level + 1);
            break;
        case StmtKind::If:
            out << "if\n";
            dump_expr(out, *stmt.expr, level + 1);
            dump_block(out, *stmt.body, level + 1);
            for (const auto& branch : stmt.elseifs) {
                indent(out, level);
                out << "elseif\n";
                dump_expr(out, *branch.cond, level + 1);
                dump_block(out, *branch.body, level + 1);
            }
            if (stmt.else_body) {
                indent(out, level);
                out << "else\n";
                dump_block(out, *stmt.else_body, level + 1);
            }
            break;
        case StmtKind::While:
            out << "while\n";
            dump_expr(out, *stmt.expr, level + 1);
            dump_block(out, *stmt.body, level + 1);
            break;
        case StmtKind::Repeat:
            out << "repeat\n";
            dump_block(out, *stmt.body, level + 1);
            dump_expr(out, *stmt.expr, level + 1);
            break;
        case StmtKind::ForNum:
            out << "for " << stmt.name << "\n";
            dump_expr(out, *stmt.expr, level + 1);
            dump_expr(out, *stmt.expr2, level + 1);
            if (stmt.expr3) dump_expr(out, *stmt.expr3, level + 1);
            dump_block(out, *stmt.body, level + 1);
            break;
        case StmtKind::ForIn:
            out << "for-in";
            for (const auto& name : stmt.names) out << " " << name;
            out << "\n";
            for (const auto& value : stmt.values) dump_expr(out, *value, level + 1);
            dump_block(out, *stmt.body, level + 1);
            break;
        case StmtKind::Goto:
            out << "goto " << stmt.name << "\n";
            break;
        case StmtKind::Label:
            out << "::" << stmt.name << "::\n";
            break;
        case StmtKind::Function:
        case StmtKind::LocalFunction:
            out << (stmt.kind == StmtKind::LocalFunction ? "local function " : "function ")
                << stmt.name << "\n";
            dump_function(out, *stmt.function, level + 1);
            break;
        case StmtKind::Return:
            out << "return\n";
            for (const auto& value : stmt.values) dump_expr(out, *value, level + 1);
            break;
        case StmtKind::Break:
            out << "break\n";
            break;
        case StmtKind::Do:
            out << "do\n";
            dump_block(out, *stmt.body, level + 1);
            break;
    }
}

void dump_block(std::ostringstream& out, const Block& block, int level) {
    for (const auto& stmt : block.stmts) {
        dump_stmt(out, *stmt, level);
    }
}

}  // namespace

std::string dump_ast(const Chunk& chunk) {
    std::ostringstream out;
    out << "chunk\n";
    if (chunk.main && chunk.main->body) {
        dump_block(out, *chunk.main->body, 1);
    }
    return out.str();
}

}  // namespace luacvt
