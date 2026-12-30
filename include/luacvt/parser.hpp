#pragma once

#include "luacvt/ast.hpp"
#include "luacvt/lexer.hpp"

#include <vector>

namespace luacvt {

class Parser {
public:
    explicit Parser(std::vector<Token> tokens, int first_function_id = 0);

    Chunk parse_chunk();
    int next_function_id() const { return next_function_id_; }

private:
    const Token& peek() const;
    const Token& previous() const;
    bool check(TokenKind kind) const;
    bool match(TokenKind kind);
    Token consume(TokenKind kind, const char* message);
    Token advance();
    [[noreturn]] void error(const std::string& message) const;

    std::unique_ptr<Block> parse_block();
    StmtPtr parse_statement();
    StmtPtr parse_local();
    StmtPtr parse_if();
    StmtPtr parse_while();
    StmtPtr parse_repeat();
    StmtPtr parse_for();
    StmtPtr parse_function(bool is_local);
    StmtPtr parse_return();
    StmtPtr parse_do();
    StmtPtr parse_goto();
    StmtPtr parse_label();
    StmtPtr parse_expr_statement();

    ExprPtr parse_expression();
    ExprPtr parse_subexpr(int limit);
    ExprPtr parse_simple();
    ExprPtr parse_prefix();
    ExprPtr parse_primary();
    ExprPtr parse_table();
    ExprPtr parse_function_expr(SourceLoc loc, std::string name = {}, bool is_method = false);
    std::vector<ExprPtr> parse_expr_list();
    std::vector<ExprPtr> parse_args();
    void parse_function_body(FunctionBody& fn, bool is_method);
    LocalAttr parse_attribute();

    std::vector<Token> tokens_;
    size_t index_ = 0;
    int next_function_id_ = 0;
    Chunk* chunk_ = nullptr;
};

}  // namespace luacvt
