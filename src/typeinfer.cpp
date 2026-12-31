#include "luacvt/typeinfer.hpp"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace luacvt {
namespace {

InferType merge_type(InferType a, InferType b) {
    if (a == InferType::Unknown || b == InferType::Unknown) return InferType::Unknown;
    if (a == b) return a;
    if ((a == InferType::Integer || a == InferType::Float) &&
        (b == InferType::Integer || b == InferType::Float)) {
        return InferType::Float;
    }
    return InferType::Unknown;
}

bool is_number(InferType t) {
    return t == InferType::Integer || t == InferType::Float;
}

class Inferencer {
public:
    void analyze(Chunk& chunk) {
        if (chunk.main) analyze_function(*chunk.main, nullptr);
        if (chunk.main) finish(chunk);
    }

    void specialize_tree(FunctionBody& fn, FunctionBody* parent) {
        FunctionBody* saved_current = current_;
        FunctionBody* saved_parent = parent_;
        parent_ = parent;
        current_ = &fn;
        if (fn.body) specialize_block(*fn.body);
        specialize_function(fn);
        current_ = saved_current;
        parent_ = saved_parent;
    }

    void finish(Chunk& chunk) {
        if (chunk.main) {
            specialize_tree(*chunk.main, nullptr);
            reinfer_tree(*chunk.main, nullptr);
        }
    }

    void specialize_block(Block& block) {
        for (auto& stmt : block.stmts) {
            if (stmt->function) specialize_tree(*stmt->function, current_);
            if (stmt->body) specialize_block(*stmt->body);
            if (stmt->else_body) specialize_block(*stmt->else_body);
            for (auto& branch : stmt->elseifs) {
                if (branch.body) specialize_block(*branch.body);
            }
            for (auto& value : stmt->values) specialize_expr(*value);
            if (stmt->expr) specialize_expr(*stmt->expr);
        }
    }

    void specialize_expr(Expr& expr) {
        if (expr.function) specialize_tree(*expr.function, current_);
        if (expr.left) specialize_expr(*expr.left);
        if (expr.right) specialize_expr(*expr.right);
        if (expr.callee) specialize_expr(*expr.callee);
        if (expr.object) specialize_expr(*expr.object);
        if (expr.key) specialize_expr(*expr.key);
        for (auto& arg : expr.args) specialize_expr(*arg);
        for (auto& field : expr.fields) {
            if (field.key) specialize_expr(*field.key);
            specialize_expr(*field.value);
        }
    }

    int param_base(const FunctionBody& fn) const {
        return fn.name.empty() ? 0 : 1;
    }

    bool params_capturable_ok(const FunctionBody& fn) const {
        int base = param_base(fn);
        for (size_t i = 0; i < fn.params.size(); ++i) {
            int idx = base + static_cast<int>(i);
            if (idx < static_cast<int>(fn.captured.size()) && fn.captured[static_cast<size_t>(idx)]) return false;
        }
        return true;
    }

    InferType collect_return(const Block& block, bool& saw, bool& multi) const {
        InferType t = InferType::Unknown;
        for (const auto& stmt : block.stmts) {
            if (stmt->kind == StmtKind::Return) {
                saw = true;
                if (stmt->values.size() != 1) {
                    multi = true;
                    continue;
                }
                InferType vt = stmt->values[0]->infer;
                t = t == InferType::Unknown ? vt : merge_type(t, vt);
            }
            if (stmt->body) {
                InferType inner = collect_return(*stmt->body, saw, multi);
                t = t == InferType::Unknown ? inner : merge_type(t, inner);
            }
            if (stmt->else_body) {
                InferType inner = collect_return(*stmt->else_body, saw, multi);
                t = t == InferType::Unknown ? inner : merge_type(t, inner);
            }
            for (const auto& branch : stmt->elseifs) {
                if (branch.body) {
                    InferType inner = collect_return(*branch.body, saw, multi);
                    t = t == InferType::Unknown ? inner : merge_type(t, inner);
                }
            }
        }
        return t;
    }

    bool try_spec(FunctionBody& fn, InferType want) {
        if (fn.is_vararg || fn.is_method || fn.has_goto || fn.params.empty()) return false;
        if (fn.body && block_has_close(*fn.body)) return false;
        if (!params_capturable_ok(fn)) return false;
        int base = param_base(fn);
        std::vector<InferType> saved = fn.local_types;
        spec_want_ = want;
        for (size_t i = 0; i < fn.params.size(); ++i) {
            int idx = base + static_cast<int>(i);
            if (idx >= static_cast<int>(fn.local_types.size())) {
                fn.local_types.resize(static_cast<size_t>(idx + 1), InferType::Unknown);
            }
            fn.local_types[static_cast<size_t>(idx)] = want;
        }
        for (int iter = 0; iter < 8; ++iter) {
            changed_ = false;
            if (fn.body) walk_block(*fn.body);
            if (!changed_) break;
        }
        if (fn.body) infer_block(*fn.body);
        bool ok = true;
        for (size_t i = 0; i < fn.params.size(); ++i) {
            int idx = base + static_cast<int>(i);
            InferType got = local_type(&fn, idx);
            if (want == InferType::Integer && got != InferType::Integer) ok = false;
            if (want == InferType::Float && got != InferType::Integer && got != InferType::Float) ok = false;
        }
        bool saw = false, multi = false;
        InferType ret = fn.body ? collect_return(*fn.body, saw, multi) : InferType::Unknown;
        if (!saw || multi) ok = false;
        if (want == InferType::Integer && ret != InferType::Integer) ok = false;
        if (want == InferType::Float && ret != InferType::Integer && ret != InferType::Float) ok = false;
        if (!ok) {
            fn.local_types = saved;
            spec_want_ = InferType::Unknown;
            if (fn.body) infer_block(*fn.body);
            return false;
        }
        fn.ret_type = ret;
        fn.spec = want == InferType::Integer ? 1 : 2;
        if (!fn.name.empty()) spec_rets_[fn.name] = ret == InferType::Integer ? InferType::Integer : InferType::Float;
        return true;
    }

    void specialize_function(FunctionBody& fn) {
        FunctionBody* saved = current_;
        current_ = &fn;
        spec_want_ = InferType::Unknown;
        if (try_spec(fn, InferType::Integer)) spec_want_ = InferType::Unknown;
        else if (try_spec(fn, InferType::Float)) spec_want_ = InferType::Unknown;
        current_ = saved;
    }

    void reinfer_tree(FunctionBody& fn, FunctionBody* parent) {
        FunctionBody* saved_current = current_;
        FunctionBody* saved_parent = parent_;
        parent_ = parent;
        current_ = &fn;
        if (fn.body) infer_block(*fn.body);
        if (fn.body) reinfer_block(*fn.body);
        current_ = saved_current;
        parent_ = saved_parent;
    }

    void reinfer_block(Block& block) {
        for (auto& stmt : block.stmts) {
            if (stmt->function) reinfer_tree(*stmt->function, current_);
            if (stmt->body) reinfer_block(*stmt->body);
            if (stmt->else_body) reinfer_block(*stmt->else_body);
            for (auto& branch : stmt->elseifs) {
                if (branch.body) reinfer_block(*branch.body);
            }
        }
    }

private:
    void analyze_function(FunctionBody& fn, FunctionBody* parent) {
        FunctionBody* saved_current = current_;
        FunctionBody* saved_parent = parent_;
        parent_ = parent;
        current_ = &fn;
        fn.local_types.assign(static_cast<size_t>(std::max(fn.nlocals, 0)), InferType::Unknown);
        fn.has_goto = fn.body ? block_has_goto(*fn.body) : false;
        for (int iter = 0; iter < 8; ++iter) {
            changed_ = false;
            if (fn.body) walk_block(*fn.body);
            if (!changed_) break;
        }
        if (fn.body) infer_block(*fn.body);
        current_ = saved_current;
        parent_ = saved_parent;
    }

    bool block_has_close(const Block& block) const {
        for (const auto& stmt : block.stmts) {
            for (auto attr : stmt->attrs) {
                if (attr == LocalAttr::Close) return true;
            }
            if (stmt->body && block_has_close(*stmt->body)) return true;
            if (stmt->else_body && block_has_close(*stmt->else_body)) return true;
            for (const auto& branch : stmt->elseifs) {
                if (branch.body && block_has_close(*branch.body)) return true;
            }
        }
        return false;
    }

    bool block_has_goto(const Block& block) const {
        for (const auto& stmt : block.stmts) {
            if (stmt->kind == StmtKind::Goto || stmt->kind == StmtKind::Label) return true;
            if (stmt->body && block_has_goto(*stmt->body)) return true;
            if (stmt->else_body && block_has_goto(*stmt->else_body)) return true;
            for (const auto& branch : stmt->elseifs) {
                if (branch.body && block_has_goto(*branch.body)) return true;
            }
        }
        return false;
    }

    void set_local(FunctionBody* fn, int index, InferType type) {
        if (!fn || index < 0) return;
        if (index >= static_cast<int>(fn->local_types.size())) {
            fn->local_types.resize(static_cast<size_t>(index + 1), InferType::Unknown);
        }
        InferType old = fn->local_types[static_cast<size_t>(index)];
        InferType next = (old == InferType::Unknown && type != InferType::Unknown) ? type : merge_type(old, type);
        if (old == InferType::Unknown && type != InferType::Unknown) next = type;
        if (old != InferType::Unknown) next = merge_type(old, type);
        if (next != old) {
            fn->local_types[static_cast<size_t>(index)] = next;
            changed_ = true;
        }
    }

    InferType local_type(FunctionBody* fn, int index) const {
        if (!fn || index < 0 || index >= static_cast<int>(fn->local_types.size())) return InferType::Unknown;
        return fn->local_types[static_cast<size_t>(index)];
    }

    InferType infer_expr(Expr& expr) {
        InferType t = InferType::Unknown;
        switch (expr.kind) {
            case ExprKind::Nil: t = InferType::Nil; break;
            case ExprKind::Bool: t = InferType::Bool; break;
            case ExprKind::Integer: t = InferType::Integer; break;
            case ExprKind::Float: t = InferType::Float; break;
            case ExprKind::String: t = InferType::String; break;
            case ExprKind::Vararg: t = InferType::Unknown; break;
            case ExprKind::Name:
                if (expr.binding == BindingKind::Local) t = local_type(current_, expr.local_index);
                else if (expr.binding == BindingKind::Upvalue && current_ &&
                         expr.upvalue_index >= 0 &&
                         expr.upvalue_index < static_cast<int>(current_->upvalues.size())) {
                    const auto& uv = current_->upvalues[static_cast<size_t>(expr.upvalue_index)];
                    if (uv.instack) t = local_type(parent_, uv.index);
                }
                break;
            case ExprKind::Unary: {
                InferType inner = infer_expr(*expr.left);
                if (expr.unary_op == UnaryOp::Not) t = InferType::Bool;
                else if (expr.unary_op == UnaryOp::Len && inner == InferType::String) t = InferType::Integer;
                else if (expr.unary_op == UnaryOp::Neg) t = inner == InferType::Integer ? InferType::Integer
                                                      : is_number(inner) ? InferType::Float
                                                                         : InferType::Unknown;
                else if (expr.unary_op == UnaryOp::BNot && inner == InferType::Integer) t = InferType::Integer;
                break;
            }
            case ExprKind::Binary: {
                InferType l = infer_expr(*expr.left);
                InferType r = infer_expr(*expr.right);
                switch (expr.binary_op) {
                    case BinaryOp::Add:
                    case BinaryOp::Sub:
                    case BinaryOp::Mul:
                    case BinaryOp::Mod:
                    case BinaryOp::IDiv:
                        if (l == InferType::Integer && r == InferType::Integer) t = InferType::Integer;
                        else if (is_number(l) && is_number(r)) t = InferType::Float;
                        break;
                    case BinaryOp::Div:
                    case BinaryOp::Pow:
                        if (is_number(l) && is_number(r)) t = InferType::Float;
                        break;
                    case BinaryOp::Concat:
                        if (l == InferType::String && r == InferType::String) t = InferType::String;
                        break;
                    case BinaryOp::Band:
                    case BinaryOp::Bor:
                    case BinaryOp::Bxor:
                    case BinaryOp::Shl:
                    case BinaryOp::Shr:
                        if (l == InferType::Integer && r == InferType::Integer) t = InferType::Integer;
                        break;
                    case BinaryOp::Eq:
                    case BinaryOp::Ne:
                    case BinaryOp::Lt:
                    case BinaryOp::Le:
                    case BinaryOp::Gt:
                    case BinaryOp::Ge:
                    case BinaryOp::And:
                    case BinaryOp::Or:
                        t = (expr.binary_op == BinaryOp::And || expr.binary_op == BinaryOp::Or)
                                ? InferType::Unknown
                                : InferType::Bool;
                        break;
                }
                break;
            }
            case ExprKind::Call:
                if (expr.method_call) infer_expr(*expr.object);
                else if (expr.callee) infer_expr(*expr.callee);
                for (auto& arg : expr.args) infer_expr(*arg);
                if (!expr.method_call && expr.callee && expr.callee->kind == ExprKind::Name) {
                    if (spec_want_ != InferType::Unknown && current_ &&
                        ((expr.callee->binding == BindingKind::Local && !current_->name.empty() &&
                          expr.callee->local_index == 0) ||
                         expr.callee->text == current_->name)) {
                        t = spec_want_;
                    } else if (expr.callee->binding == BindingKind::Global) {
                        auto it = spec_rets_.find(expr.callee->text);
                        if (it != spec_rets_.end()) t = it->second;
                    }
                }
                break;
            case ExprKind::Index:
                infer_expr(*expr.object);
                infer_expr(*expr.key);
                break;
            case ExprKind::Table:
                for (auto& field : expr.fields) {
                    if (field.key) infer_expr(*field.key);
                    infer_expr(*field.value);
                }
                break;
            case ExprKind::Function:
                if (expr.function) analyze_function(*expr.function, current_);
                break;
        }
        expr.infer = t;
        return t;
    }

    void walk_block(Block& block) {
        for (auto& stmt : block.stmts) walk_stmt(*stmt);
    }

    void infer_block(Block& block) {
        for (auto& stmt : block.stmts) infer_stmt(*stmt);
    }

    void walk_stmt(Stmt& stmt) {
        switch (stmt.kind) {
            case StmtKind::Local:
                for (size_t i = 0; i < stmt.names.size(); ++i) {
                    InferType t = InferType::Nil;
                    if (i < stmt.values.size()) t = infer_expr(*stmt.values[i]);
                    else if (i == stmt.names.size() - 1 && !stmt.values.empty() &&
                             (stmt.values.back()->kind == ExprKind::Call ||
                              stmt.values.back()->kind == ExprKind::Vararg)) {
                        t = InferType::Unknown;
                    }
                    if (i < stmt.local_indices.size()) set_local(current_, stmt.local_indices[i], t);
                }
                break;
            case StmtKind::Assign:
                for (auto& value : stmt.values) infer_expr(*value);
                for (size_t i = 0; i < stmt.targets.size(); ++i) {
                    infer_expr(*stmt.targets[i]);
                    InferType t = InferType::Unknown;
                    if (i < stmt.values.size()) t = stmt.values[i]->infer;
                    else if (!stmt.values.empty() &&
                             (stmt.values.back()->kind == ExprKind::Call ||
                              stmt.values.back()->kind == ExprKind::Vararg)) {
                        t = InferType::Unknown;
                    } else {
                        t = InferType::Nil;
                    }
                    if (stmt.targets[i]->kind == ExprKind::Name &&
                        stmt.targets[i]->binding == BindingKind::Local) {
                        set_local(current_, stmt.targets[i]->local_index, t);
                    } else if (stmt.targets[i]->kind == ExprKind::Name &&
                               stmt.targets[i]->binding == BindingKind::Upvalue && current_ &&
                               stmt.targets[i]->upvalue_index >= 0 &&
                               stmt.targets[i]->upvalue_index < static_cast<int>(current_->upvalues.size())) {
                        const auto& uv = current_->upvalues[static_cast<size_t>(stmt.targets[i]->upvalue_index)];
                        if (uv.instack) set_local(parent_, uv.index, t);
                    }
                }
                break;
            case StmtKind::Call:
                infer_expr(*stmt.expr);
                break;
            case StmtKind::If:
                infer_expr(*stmt.expr);
                walk_block(*stmt.body);
                for (auto& branch : stmt.elseifs) {
                    infer_expr(*branch.cond);
                    walk_block(*branch.body);
                }
                if (stmt.else_body) walk_block(*stmt.else_body);
                break;
            case StmtKind::While:
                infer_expr(*stmt.expr);
                walk_block(*stmt.body);
                break;
            case StmtKind::Repeat:
                walk_block(*stmt.body);
                infer_expr(*stmt.expr);
                break;
            case StmtKind::ForNum: {
                InferType a = infer_expr(*stmt.expr);
                InferType b = infer_expr(*stmt.expr2);
                InferType c = stmt.expr3 ? infer_expr(*stmt.expr3) : InferType::Integer;
                InferType t = InferType::Unknown;
                if (a == InferType::Integer && b == InferType::Integer && c == InferType::Integer) {
                    t = InferType::Integer;
                } else if (is_number(a) && is_number(b) && is_number(c)) {
                    t = InferType::Float;
                }
                if (!stmt.local_indices.empty()) set_local(current_, stmt.local_indices[0], t);
                walk_block(*stmt.body);
                break;
            }
            case StmtKind::ForIn:
                for (auto& value : stmt.values) infer_expr(*value);
                for (int idx : stmt.local_indices) set_local(current_, idx, InferType::Unknown);
                walk_block(*stmt.body);
                break;
            case StmtKind::Function:
                for (auto& target : stmt.targets) infer_expr(*target);
                if (stmt.function) analyze_function(*stmt.function, current_);
                break;
            case StmtKind::LocalFunction:
                if (!stmt.local_indices.empty()) set_local(current_, stmt.local_indices[0], InferType::Unknown);
                if (stmt.function) analyze_function(*stmt.function, current_);
                break;
            case StmtKind::Return:
                for (auto& value : stmt.values) infer_expr(*value);
                break;
            case StmtKind::Do:
                walk_block(*stmt.body);
                break;
            default:
                break;
        }
    }

    void infer_stmt(Stmt& stmt) {
        walk_stmt(stmt);
    }

    FunctionBody* current_ = nullptr;
    FunctionBody* parent_ = nullptr;
    bool changed_ = false;
    InferType spec_want_ = InferType::Unknown;
    std::unordered_map<std::string, InferType> spec_rets_;
};

}  // namespace

void TypeInfer::analyze(Chunk& chunk) {
    Inferencer inferencer;
    inferencer.analyze(chunk);
}

}  // namespace luacvt
