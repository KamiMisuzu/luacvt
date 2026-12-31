#pragma once

#include "luacvt/common.hpp"
#include "luacvt/token.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace luacvt {

enum class BindingKind { Unresolved, Local, Upvalue, Global };
enum class InferType { Unknown, Nil, Bool, Integer, Float, String };

struct Expr;
struct Stmt;
struct Block;
struct FunctionBody;

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

enum class ExprKind {
    Nil, Bool, Integer, Float, String, Name, Unary, Binary, Call, Index, Table, Function, Vararg
};

enum class UnaryOp { Neg, Not, Len, BNot };
enum class BinaryOp {
    Add, Sub, Mul, Div, IDiv, Mod, Pow, Concat,
    Band, Bor, Bxor, Shl, Shr,
    Eq, Ne, Lt, Le, Gt, Ge,
    And, Or
};

struct TableField {
    ExprPtr key;
    ExprPtr value;
};

struct Expr {
    ExprKind kind;
    SourceLoc loc;
    BindingKind binding = BindingKind::Unresolved;
    int local_index = -1;
    int upvalue_index = -1;
    InferType infer = InferType::Unknown;

    bool bool_value = false;
    std::int64_t integer_value = 0;
    double number_value = 0.0;
    std::string text;
    UnaryOp unary_op = UnaryOp::Neg;
    BinaryOp binary_op = BinaryOp::Add;
    ExprPtr left;
    ExprPtr right;
    ExprPtr callee;
    ExprPtr object;
    ExprPtr key;
    std::vector<ExprPtr> args;
    bool method_call = false;
    std::vector<TableField> fields;
    std::unique_ptr<FunctionBody> function;

    static ExprPtr make(ExprKind kind, SourceLoc loc);
};

enum class StmtKind {
    Local, Assign, Call, If, While, Repeat, ForNum, ForIn, Function, LocalFunction,
    Return, Break, Do, Goto, Label
};

enum class LocalAttr { None, Const, Close };

struct ElseIf {
    ExprPtr cond;
    std::unique_ptr<Block> body;
};

struct Stmt {
    StmtKind kind;
    SourceLoc loc;

    std::vector<std::string> names;
    std::vector<LocalAttr> attrs;
    std::vector<int> local_indices;
    std::vector<ExprPtr> targets;
    std::vector<ExprPtr> values;
    ExprPtr expr;
    ExprPtr expr2;
    ExprPtr expr3;
    std::unique_ptr<Block> body;
    std::unique_ptr<Block> else_body;
    std::vector<ElseIf> elseifs;
    std::string name;
    std::unique_ptr<FunctionBody> function;
    bool is_global_function = false;

    static StmtPtr make(StmtKind kind, SourceLoc loc);
};

struct Block {
    SourceLoc loc;
    std::vector<StmtPtr> stmts;
};

struct UpvalDesc {
    std::string name;
    bool instack = true;
    int index = 0;
    bool is_const = false;
};

struct FunctionBody {
    SourceLoc loc;
    std::string name;
    std::vector<std::string> params;
    std::vector<LocalAttr> param_attrs;
    bool is_vararg = false;
    bool is_method = false;
    std::unique_ptr<Block> body;
    int id = -1;
    int nlocals = 0;
    std::vector<char> captured;
    std::vector<UpvalDesc> upvalues;
    std::vector<InferType> local_types;
    InferType ret_type = InferType::Unknown;
    int spec = 0;
    bool has_goto = false;
};

struct Chunk {
    std::unique_ptr<FunctionBody> main;
    std::vector<FunctionBody*> functions;
};

std::string dump_ast(const Chunk& chunk);
const char* unary_op_name(UnaryOp op);
const char* binary_op_name(BinaryOp op);
ExprPtr clone_expr(const Expr& expr);

}  // namespace luacvt
