#include "luacvt/sema.hpp"

#include "luacvt/common.hpp"

#include <string>
#include <vector>

namespace luacvt {
namespace {

struct Local {
    std::string name;
    int index = 0;
    bool captured = false;
    bool is_const = false;
};

struct FuncCtx {
    FunctionBody* fn = nullptr;
    FuncCtx* parent = nullptr;
    std::vector<std::vector<Local>> scopes;
    int next_local = 0;
};

class Analyzer {
public:
    void analyze(Chunk& chunk) {
        if (chunk.main) analyze_function(*chunk.main, nullptr, true);
    }

private:
    void analyze_function(FunctionBody& fn, FuncCtx* parent, bool is_chunk) {
        FuncCtx ctx;
        ctx.fn = &fn;
        ctx.parent = parent;
        current_ = &ctx;
        push_scope();
        if (!is_chunk) {
            if (!fn.name.empty()) declare_local(fn.name);
            for (size_t i = 0; i < fn.params.size(); ++i) {
                bool is_const = i < fn.param_attrs.size() && fn.param_attrs[i] == LocalAttr::Const;
                declare_local(fn.params[i], is_const);
            }
        }
        if (fn.body) analyze_block(*fn.body);
        pop_scope();
        fn.nlocals = ctx.next_local;
        if (static_cast<int>(fn.captured.size()) < fn.nlocals) {
            fn.captured.resize(static_cast<size_t>(fn.nlocals), 0);
        }
        current_ = parent;
    }

    void push_scope() { current_->scopes.emplace_back(); }
    void pop_scope() {
        for (auto& local : current_->scopes.back()) {
            if (local.captured && current_->fn && local.index >= 0) {
                if (static_cast<int>(current_->fn->captured.size()) <= local.index) {
                    current_->fn->captured.resize(static_cast<size_t>(local.index + 1), 0);
                }
                current_->fn->captured[static_cast<size_t>(local.index)] = 1;
            }
        }
        current_->scopes.pop_back();
    }

    int declare_local(const std::string& name, bool is_const = false) {
        Local local{name, current_->next_local++, false, is_const};
        current_->scopes.back().push_back(local);
        return local.index;
    }

    void check_const_assign(const Expr& target) {
        if (target.kind != ExprKind::Name) return;
        if (target.binding == BindingKind::Local) {
            if (Local* local = lookup_local_by_index(current_, target.local_index)) {
                if (local->is_const) {
                    throw CompileError(target.loc, "attempt to assign to const variable '" + target.text + "'");
                }
            }
            return;
        }
        if (target.binding == BindingKind::Upvalue && current_ && current_->fn &&
            target.upvalue_index >= 0 &&
            target.upvalue_index < static_cast<int>(current_->fn->upvalues.size()) &&
            current_->fn->upvalues[static_cast<size_t>(target.upvalue_index)].is_const) {
            throw CompileError(target.loc, "attempt to assign to const variable '" + target.text + "'");
        }
    }

    Local* lookup_local_by_index(FuncCtx* ctx, int index) {
        if (!ctx) return nullptr;
        for (auto& scope : ctx->scopes) {
            for (auto& local : scope) {
                if (local.index == index) return &local;
            }
        }
        return nullptr;
    }

    Local* lookup_local(FuncCtx* ctx, const std::string& name) {
        for (auto scope = ctx->scopes.rbegin(); scope != ctx->scopes.rend(); ++scope) {
            for (auto it = scope->rbegin(); it != scope->rend(); ++it) {
                if (it->name == name) return &*it;
            }
        }
        return nullptr;
    }

    int add_upvalue(FuncCtx* ctx, const std::string& name, bool instack, int index) {
        for (size_t i = 0; i < ctx->fn->upvalues.size(); ++i) {
            const auto& uv = ctx->fn->upvalues[i];
            if (uv.name == name && uv.instack == instack && uv.index == index) {
                return static_cast<int>(i);
            }
        }
        UpvalDesc uv{name, instack, index, false};
        if (instack) {
            if (Local* local = lookup_local_by_index(ctx->parent, index)) uv.is_const = local->is_const;
        } else if (ctx->parent && ctx->parent->fn && index >= 0 &&
                   index < static_cast<int>(ctx->parent->fn->upvalues.size())) {
            uv.is_const = ctx->parent->fn->upvalues[static_cast<size_t>(index)].is_const;
        }
        ctx->fn->upvalues.push_back(uv);
        return static_cast<int>(ctx->fn->upvalues.size() - 1);
    }

    bool resolve_upvalue(FuncCtx* ctx, const std::string& name, int& uvindex) {
        if (!ctx || !ctx->parent) return false;
        if (Local* local = lookup_local(ctx->parent, name)) {
            local->captured = true;
            uvindex = add_upvalue(ctx, name, true, local->index);
            return true;
        }
        int parent_uv = -1;
        if (resolve_upvalue(ctx->parent, name, parent_uv)) {
            uvindex = add_upvalue(ctx, name, false, parent_uv);
            return true;
        }
        return false;
    }

    void analyze_block(Block& block) {
        push_scope();
        for (auto& stmt : block.stmts) analyze_stmt(*stmt);
        pop_scope();
    }

    void analyze_block_keep_scope(Block& block) {
        for (auto& stmt : block.stmts) analyze_stmt(*stmt);
    }

    void analyze_nested(FunctionBody& fn) {
        FuncCtx* parent = current_;
        analyze_function(fn, parent, false);
        current_ = parent;
    }

    void analyze_stmt(Stmt& stmt) {
        switch (stmt.kind) {
            case StmtKind::Local:
                for (auto& value : stmt.values) analyze_expr(*value);
                for (size_t i = 0; i < stmt.names.size(); ++i) {
                    bool is_const = i < stmt.attrs.size() && stmt.attrs[i] == LocalAttr::Const;
                    stmt.local_indices.push_back(declare_local(stmt.names[i], is_const));
                }
                break;
            case StmtKind::Assign:
                for (auto& value : stmt.values) analyze_expr(*value);
                for (auto& target : stmt.targets) {
                    analyze_expr(*target);
                    check_const_assign(*target);
                }
                break;
            case StmtKind::Call:
                analyze_expr(*stmt.expr);
                break;
            case StmtKind::If:
                analyze_expr(*stmt.expr);
                analyze_block(*stmt.body);
                for (auto& branch : stmt.elseifs) {
                    analyze_expr(*branch.cond);
                    analyze_block(*branch.body);
                }
                if (stmt.else_body) analyze_block(*stmt.else_body);
                break;
            case StmtKind::While:
                analyze_expr(*stmt.expr);
                analyze_block(*stmt.body);
                break;
            case StmtKind::Repeat:
                analyze_block(*stmt.body);
                analyze_expr(*stmt.expr);
                break;
            case StmtKind::ForNum:
                analyze_expr(*stmt.expr);
                analyze_expr(*stmt.expr2);
                if (stmt.expr3) analyze_expr(*stmt.expr3);
                push_scope();
                stmt.local_indices.push_back(declare_local(stmt.name, true));
                analyze_block_keep_scope(*stmt.body);
                pop_scope();
                break;
            case StmtKind::ForIn:
                for (auto& value : stmt.values) analyze_expr(*value);
                push_scope();
                for (const auto& name : stmt.names) {
                    stmt.local_indices.push_back(declare_local(name));
                }
                analyze_block_keep_scope(*stmt.body);
                pop_scope();
                break;
            case StmtKind::Function:
                for (auto& target : stmt.targets) {
                    analyze_expr(*target);
                    check_const_assign(*target);
                }
                if (stmt.function) analyze_nested(*stmt.function);
                break;
            case StmtKind::LocalFunction:
                stmt.local_indices.push_back(declare_local(stmt.name));
                if (stmt.function) analyze_nested(*stmt.function);
                break;
            case StmtKind::Return:
                for (auto& value : stmt.values) analyze_expr(*value);
                break;
            case StmtKind::Break:
            case StmtKind::Goto:
            case StmtKind::Label:
                break;
            case StmtKind::Do:
                analyze_block(*stmt.body);
                break;
        }
    }

    void analyze_expr(Expr& expr) {
        switch (expr.kind) {
            case ExprKind::Nil:
            case ExprKind::Bool:
            case ExprKind::Integer:
            case ExprKind::Float:
            case ExprKind::String:
            case ExprKind::Vararg:
                break;
            case ExprKind::Name:
                if (Local* local = lookup_local(current_, expr.text)) {
                    expr.binding = BindingKind::Local;
                    expr.local_index = local->index;
                } else {
                    int uv = -1;
                    if (resolve_upvalue(current_, expr.text, uv)) {
                        expr.binding = BindingKind::Upvalue;
                        expr.upvalue_index = uv;
                    } else {
                        expr.binding = BindingKind::Global;
                    }
                }
                break;
            case ExprKind::Unary:
                analyze_expr(*expr.left);
                break;
            case ExprKind::Binary:
                analyze_expr(*expr.left);
                analyze_expr(*expr.right);
                break;
            case ExprKind::Call:
                if (expr.method_call) {
                    analyze_expr(*expr.object);
                } else {
                    analyze_expr(*expr.callee);
                }
                for (auto& arg : expr.args) analyze_expr(*arg);
                break;
            case ExprKind::Index:
                analyze_expr(*expr.object);
                analyze_expr(*expr.key);
                break;
            case ExprKind::Table:
                for (auto& field : expr.fields) {
                    if (field.key) analyze_expr(*field.key);
                    analyze_expr(*field.value);
                }
                break;
            case ExprKind::Function:
                if (expr.function) analyze_nested(*expr.function);
                break;
        }
    }

    FuncCtx* current_ = nullptr;
};

}  // namespace

void Sema::analyze(Chunk& chunk) {
    Analyzer analyzer;
    analyzer.analyze(chunk);
}

}  // namespace luacvt
