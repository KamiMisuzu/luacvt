#include "luacvt/ir.hpp"

#include <algorithm>
#include <sstream>

namespace luacvt {
namespace {

class Lowering {
public:
    IRModule lower(const Chunk& chunk) {
        IRModule module;
        if (chunk.main) module.functions.push_back(lower_function(*chunk.main));
        for (FunctionBody* fn : chunk.functions) {
            if (fn != chunk.main.get()) {
                module.functions.push_back(lower_function(*fn));
            }
        }
        return module;
    }

private:
    IRFunction lower_function(const FunctionBody& fn) {
        current_ = IRFunction{};
        current_.name = fn.name.empty() ? "anon" : fn.name;
        current_.id = fn.id;
        next_reg_ = 0;
        if (fn.body) lower_block(*fn.body);
        emit_return(-1);
        return current_;
    }

    int new_reg() { return next_reg_++; }

    void emit(IRInst inst) { current_.insts.push_back(std::move(inst)); }

    void emit_return(int reg) {
        IRInst inst;
        inst.op = IROp::Return;
        inst.a = reg;
        emit(inst);
    }

    void lower_block(const Block& block) {
        for (const auto& stmt : block.stmts) lower_stmt(*stmt);
    }

    int lower_expr(const Expr& expr) {
        IRInst inst;
        switch (expr.kind) {
            case ExprKind::Nil:
                inst.op = IROp::ConstNil;
                inst.dest = new_reg();
                emit(inst);
                return inst.dest;
            case ExprKind::Bool:
                inst.op = IROp::ConstBool;
                inst.dest = new_reg();
                inst.imm = expr.bool_value ? 1 : 0;
                emit(inst);
                return inst.dest;
            case ExprKind::Integer:
                inst.op = IROp::ConstNumber;
                inst.dest = new_reg();
                inst.number = static_cast<double>(expr.integer_value);
                emit(inst);
                return inst.dest;
            case ExprKind::Float:
                inst.op = IROp::ConstNumber;
                inst.dest = new_reg();
                inst.number = expr.number_value;
                emit(inst);
                return inst.dest;
            case ExprKind::Vararg:
                inst.op = IROp::ConstNil;
                inst.dest = new_reg();
                emit(inst);
                return inst.dest;
            case ExprKind::String:
                inst.op = IROp::ConstString;
                inst.dest = new_reg();
                inst.text = expr.text;
                emit(inst);
                return inst.dest;
            case ExprKind::Name:
                inst.op = (expr.binding == BindingKind::Local || expr.binding == BindingKind::Upvalue)
                              ? IROp::LoadLocal
                              : IROp::LoadGlobal;
                inst.dest = new_reg();
                inst.imm = expr.local_index;
                inst.text = expr.text;
                emit(inst);
                return inst.dest;
            case ExprKind::Unary:
                inst.op = IROp::Unary;
                inst.a = lower_expr(*expr.left);
                inst.dest = new_reg();
                inst.text = unary_op_name(expr.unary_op);
                emit(inst);
                return inst.dest;
            case ExprKind::Binary:
                inst.op = IROp::Binary;
                inst.a = lower_expr(*expr.left);
                inst.b = lower_expr(*expr.right);
                inst.dest = new_reg();
                inst.text = binary_op_name(expr.binary_op);
                emit(inst);
                return inst.dest;
            case ExprKind::Call: {
                int callee = -1;
                std::vector<int> args;
                if (expr.method_call) {
                    int recv = lower_expr(*expr.object);
                    IRInst get;
                    get.op = IROp::GetTable;
                    get.a = recv;
                    get.dest = new_reg();
                    get.text = expr.text;
                    emit(get);
                    callee = get.dest;
                    args.push_back(recv);
                } else {
                    callee = lower_expr(*expr.callee);
                }
                for (const auto& arg : expr.args) args.push_back(lower_expr(*arg));
                inst.op = IROp::Call;
                inst.a = callee;
                inst.dest = new_reg();
                inst.imm = static_cast<int>(args.size());
                emit(inst);
                return inst.dest;
            }
            case ExprKind::Index:
                inst.op = IROp::GetTable;
                inst.a = lower_expr(*expr.object);
                inst.b = lower_expr(*expr.key);
                inst.dest = new_reg();
                emit(inst);
                return inst.dest;
            case ExprKind::Table: {
                inst.op = IROp::NewTable;
                inst.dest = new_reg();
                emit(inst);
                int table = inst.dest;
                for (const auto& field : expr.fields) {
                    IRInst set;
                    set.op = IROp::SetTableField;
                    set.a = table;
                    set.b = field.key ? lower_expr(*field.key) : -1;
                    set.c = lower_expr(*field.value);
                    emit(set);
                }
                return table;
            }
            case ExprKind::Function:
                inst.op = IROp::ConstString;
                inst.dest = new_reg();
                inst.text = expr.function ? expr.function->name : "function";
                emit(inst);
                return inst.dest;
        }
        return -1;
    }

    void lower_stmt(const Stmt& stmt) {
        switch (stmt.kind) {
            case StmtKind::Local:
                for (size_t i = 0; i < stmt.names.size(); ++i) {
                    int value = i < stmt.values.size() ? lower_expr(*stmt.values[i]) : -1;
                    IRInst inst;
                    inst.op = IROp::StoreLocal;
                    inst.imm = i < stmt.local_indices.size() ? stmt.local_indices[i] : static_cast<int>(i);
                    inst.a = value;
                    inst.text = stmt.names[i];
                    emit(inst);
                    current_.nlocals = std::max(current_.nlocals, inst.imm + 1);
                }
                break;
            case StmtKind::Assign:
                for (size_t i = 0; i < stmt.targets.size(); ++i) {
                    int value = i < stmt.values.size() ? lower_expr(*stmt.values[i]) : -1;
                    const Expr& target = *stmt.targets[i];
                    IRInst inst;
                    inst.a = value;
                    if (target.kind == ExprKind::Name && target.binding == BindingKind::Local) {
                        inst.op = IROp::StoreLocal;
                        inst.imm = target.local_index;
                        inst.text = target.text;
                    } else if (target.kind == ExprKind::Name) {
                        inst.op = IROp::StoreGlobal;
                        inst.text = target.text;
                    } else if (target.kind == ExprKind::Index) {
                        inst.op = IROp::SetTable;
                        inst.b = lower_expr(*target.object);
                        inst.c = lower_expr(*target.key);
                    }
                    emit(inst);
                }
                break;
            case StmtKind::Call:
                lower_expr(*stmt.expr);
                break;
            case StmtKind::If:
            case StmtKind::While:
            case StmtKind::Repeat:
            case StmtKind::ForNum:
            case StmtKind::ForIn:
            case StmtKind::Do:
                if (stmt.expr) lower_expr(*stmt.expr);
                if (stmt.expr2) lower_expr(*stmt.expr2);
                if (stmt.expr3) lower_expr(*stmt.expr3);
                for (const auto& value : stmt.values) lower_expr(*value);
                if (stmt.body) lower_block(*stmt.body);
                for (const auto& branch : stmt.elseifs) {
                    lower_expr(*branch.cond);
                    lower_block(*branch.body);
                }
                if (stmt.else_body) lower_block(*stmt.else_body);
                break;
            case StmtKind::Function:
            case StmtKind::LocalFunction:
            case StmtKind::Goto:
            case StmtKind::Label:
                break;
            case StmtKind::Return:
                emit_return(stmt.values.empty() ? -1 : lower_expr(*stmt.values[0]));
                break;
            case StmtKind::Break:
                break;
        }
    }

    IRFunction current_;
    int next_reg_ = 0;
};

const char* irop_name(IROp op) {
    switch (op) {
        case IROp::Nop: return "nop";
        case IROp::ConstNil: return "const.nil";
        case IROp::ConstBool: return "const.bool";
        case IROp::ConstNumber: return "const.num";
        case IROp::ConstString: return "const.str";
        case IROp::LoadLocal: return "load.local";
        case IROp::StoreLocal: return "store.local";
        case IROp::LoadGlobal: return "load.global";
        case IROp::StoreGlobal: return "store.global";
        case IROp::Unary: return "unary";
        case IROp::Binary: return "binary";
        case IROp::Call: return "call";
        case IROp::GetTable: return "gettable";
        case IROp::SetTable: return "settable";
        case IROp::NewTable: return "newtable";
        case IROp::SetTableField: return "setfield";
        case IROp::Jump: return "jump";
        case IROp::Branch: return "branch";
        case IROp::Label: return "label";
        case IROp::Return: return "return";
    }
    return "?";
}

}  // namespace

IRModule lower_to_ir(const Chunk& chunk) {
    Lowering lowering;
    return lowering.lower(chunk);
}

std::string dump_ir(const IRModule& module) {
    std::ostringstream out;
    for (const auto& fn : module.functions) {
        out << "function " << fn.name << " #" << fn.id << "\n";
        for (const auto& inst : fn.insts) {
            out << "  " << irop_name(inst.op);
            if (inst.dest >= 0) out << " r" << inst.dest;
            if (inst.a >= 0) out << " r" << inst.a;
            if (inst.b >= 0) out << " r" << inst.b;
            if (inst.c >= 0) out << " r" << inst.c;
            if (!inst.text.empty()) out << " " << inst.text;
            if (inst.op == IROp::ConstNumber) out << " " << inst.number;
            if (inst.op == IROp::ConstBool) out << " " << inst.imm;
            out << "\n";
        }
    }
    return out.str();
}

}  // namespace luacvt
