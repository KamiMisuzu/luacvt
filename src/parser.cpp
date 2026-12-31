#include "luacvt/parser.hpp"

namespace luacvt {
namespace {

struct Priority {
    int left;
    int right;
};

bool get_binop(TokenKind kind, BinaryOp& op, Priority& pri) {
    switch (kind) {
        case TokenKind::Plus: op = BinaryOp::Add; pri = {10, 10}; return true;
        case TokenKind::Minus: op = BinaryOp::Sub; pri = {10, 10}; return true;
        case TokenKind::Star: op = BinaryOp::Mul; pri = {11, 11}; return true;
        case TokenKind::Percent: op = BinaryOp::Mod; pri = {11, 11}; return true;
        case TokenKind::Caret: op = BinaryOp::Pow; pri = {14, 13}; return true;
        case TokenKind::Slash: op = BinaryOp::Div; pri = {11, 11}; return true;
        case TokenKind::IDiv: op = BinaryOp::IDiv; pri = {11, 11}; return true;
        case TokenKind::Amp: op = BinaryOp::Band; pri = {6, 6}; return true;
        case TokenKind::Pipe: op = BinaryOp::Bor; pri = {4, 4}; return true;
        case TokenKind::Tilde: op = BinaryOp::Bxor; pri = {5, 5}; return true;
        case TokenKind::Shl: op = BinaryOp::Shl; pri = {7, 7}; return true;
        case TokenKind::Shr: op = BinaryOp::Shr; pri = {7, 7}; return true;
        case TokenKind::Concat: op = BinaryOp::Concat; pri = {9, 8}; return true;
        case TokenKind::Eq: op = BinaryOp::Eq; pri = {3, 3}; return true;
        case TokenKind::Ne: op = BinaryOp::Ne; pri = {3, 3}; return true;
        case TokenKind::Lt: op = BinaryOp::Lt; pri = {3, 3}; return true;
        case TokenKind::Le: op = BinaryOp::Le; pri = {3, 3}; return true;
        case TokenKind::Gt: op = BinaryOp::Gt; pri = {3, 3}; return true;
        case TokenKind::Ge: op = BinaryOp::Ge; pri = {3, 3}; return true;
        case TokenKind::And: op = BinaryOp::And; pri = {2, 2}; return true;
        case TokenKind::Or: op = BinaryOp::Or; pri = {1, 1}; return true;
        default: return false;
    }
}

constexpr int kUnaryPriority = 12;

}  // namespace

Parser::Parser(std::vector<Token> tokens, int first_function_id)
    : tokens_(std::move(tokens)), next_function_id_(first_function_id) {}

const Token& Parser::peek() const { return tokens_[index_]; }
const Token& Parser::previous() const { return tokens_[index_ - 1]; }
bool Parser::check(TokenKind kind) const { return peek().kind == kind; }

bool Parser::match(TokenKind kind) {
    if (!check(kind)) return false;
    advance();
    return true;
}

Token Parser::advance() {
    if (peek().kind != TokenKind::Eof) ++index_;
    return previous();
}

Token Parser::consume(TokenKind kind, const char* message) {
    if (check(kind)) return advance();
    error(message);
}

void Parser::error(const std::string& message) const {
    throw CompileError(peek().loc, message + ", got '" + peek().lexeme + "'");
}

Chunk Parser::parse_chunk() {
    Chunk chunk;
    chunk_ = &chunk;
    chunk.main = std::make_unique<FunctionBody>();
    chunk.main->name = "chunk";
    chunk.main->id = next_function_id_++;
    chunk.main->loc = peek().loc;
    chunk.main->is_vararg = true;
    chunk.functions.push_back(chunk.main.get());
    chunk.main->body = parse_block();
    consume(TokenKind::Eof, "expected end of file");
    chunk_ = nullptr;
    return chunk;
}

std::unique_ptr<Block> Parser::parse_block() {
    auto block = std::make_unique<Block>();
    block->loc = peek().loc;
    while (!check(TokenKind::Eof) && !check(TokenKind::End) && !check(TokenKind::Else) &&
           !check(TokenKind::Elseif) && !check(TokenKind::Until)) {
        if (match(TokenKind::Semi)) continue;
        if (check(TokenKind::Return)) {
            block->stmts.push_back(parse_return());
            match(TokenKind::Semi);
            break;
        }
        block->stmts.push_back(parse_statement());
        match(TokenKind::Semi);
    }
    return block;
}

StmtPtr Parser::parse_statement() {
    if (match(TokenKind::Local)) return parse_local();
    if (match(TokenKind::If)) return parse_if();
    if (match(TokenKind::While)) return parse_while();
    if (match(TokenKind::Repeat)) return parse_repeat();
    if (match(TokenKind::For)) return parse_for();
    if (match(TokenKind::Function)) return parse_function(false);
    if (match(TokenKind::Do)) return parse_do();
    if (match(TokenKind::Break)) return Stmt::make(StmtKind::Break, previous().loc);
    if (match(TokenKind::Goto)) return parse_goto();
    if (match(TokenKind::DbColon)) return parse_label();
    return parse_expr_statement();
}

LocalAttr Parser::parse_attribute() {
    if (!match(TokenKind::Lt)) return LocalAttr::None;
    Token name = consume(TokenKind::Name, "expected attribute name");
    consume(TokenKind::Gt, "expected '>'");
    if (name.lexeme == "const") return LocalAttr::Const;
    if (name.lexeme == "close") return LocalAttr::Close;
    error("unknown attribute");
}

StmtPtr Parser::parse_local() {
    SourceLoc loc = previous().loc;
    if (match(TokenKind::Function)) {
        auto stmt = parse_function(true);
        stmt->loc = loc;
        return stmt;
    }
    auto stmt = Stmt::make(StmtKind::Local, loc);
    stmt->names.push_back(consume(TokenKind::Name, "expected local name").lexeme);
    stmt->attrs.push_back(parse_attribute());
    while (match(TokenKind::Comma)) {
        stmt->names.push_back(consume(TokenKind::Name, "expected local name").lexeme);
        stmt->attrs.push_back(parse_attribute());
    }
    if (match(TokenKind::Assign)) stmt->values = parse_expr_list();
    return stmt;
}

StmtPtr Parser::parse_if() {
    auto stmt = Stmt::make(StmtKind::If, previous().loc);
    stmt->expr = parse_expression();
    consume(TokenKind::Then, "expected 'then'");
    stmt->body = parse_block();
    while (match(TokenKind::Elseif)) {
        ElseIf branch;
        branch.cond = parse_expression();
        consume(TokenKind::Then, "expected 'then'");
        branch.body = parse_block();
        stmt->elseifs.push_back(std::move(branch));
    }
    if (match(TokenKind::Else)) stmt->else_body = parse_block();
    consume(TokenKind::End, "expected 'end'");
    return stmt;
}

StmtPtr Parser::parse_while() {
    auto stmt = Stmt::make(StmtKind::While, previous().loc);
    stmt->expr = parse_expression();
    consume(TokenKind::Do, "expected 'do'");
    stmt->body = parse_block();
    consume(TokenKind::End, "expected 'end'");
    return stmt;
}

StmtPtr Parser::parse_repeat() {
    auto stmt = Stmt::make(StmtKind::Repeat, previous().loc);
    stmt->body = parse_block();
    consume(TokenKind::Until, "expected 'until'");
    stmt->expr = parse_expression();
    return stmt;
}

StmtPtr Parser::parse_for() {
    SourceLoc loc = previous().loc;
    std::string name = consume(TokenKind::Name, "expected loop variable").lexeme;
    if (match(TokenKind::Assign)) {
        auto stmt = Stmt::make(StmtKind::ForNum, loc);
        stmt->name = name;
        stmt->names.push_back(name);
        stmt->expr = parse_expression();
        consume(TokenKind::Comma, "expected ','");
        stmt->expr2 = parse_expression();
        if (match(TokenKind::Comma)) stmt->expr3 = parse_expression();
        consume(TokenKind::Do, "expected 'do'");
        stmt->body = parse_block();
        consume(TokenKind::End, "expected 'end'");
        return stmt;
    }
    auto stmt = Stmt::make(StmtKind::ForIn, loc);
    stmt->names.push_back(name);
    while (match(TokenKind::Comma)) {
        stmt->names.push_back(consume(TokenKind::Name, "expected loop variable").lexeme);
    }
    consume(TokenKind::In, "expected '=' or 'in'");
    stmt->values = parse_expr_list();
    consume(TokenKind::Do, "expected 'do'");
    stmt->body = parse_block();
    consume(TokenKind::End, "expected 'end'");
    return stmt;
}

void Parser::parse_function_body(FunctionBody& fn, bool is_method) {
    consume(TokenKind::LParen, "expected '('");
    if (is_method) {
        fn.is_method = true;
        fn.params.push_back("self");
        fn.param_attrs.push_back(LocalAttr::None);
    }
    if (!check(TokenKind::RParen)) {
        if (match(TokenKind::Dots)) {
            fn.is_vararg = true;
        } else {
            fn.params.push_back(consume(TokenKind::Name, "expected parameter").lexeme);
            fn.param_attrs.push_back(parse_attribute());
            while (match(TokenKind::Comma)) {
                if (match(TokenKind::Dots)) {
                    fn.is_vararg = true;
                    break;
                }
                fn.params.push_back(consume(TokenKind::Name, "expected parameter").lexeme);
                fn.param_attrs.push_back(parse_attribute());
            }
        }
    }
    consume(TokenKind::RParen, "expected ')'");
    fn.body = parse_block();
    consume(TokenKind::End, "expected 'end'");
}

StmtPtr Parser::parse_function(bool is_local) {
    SourceLoc loc = previous().loc;
    auto stmt = Stmt::make(is_local ? StmtKind::LocalFunction : StmtKind::Function, loc);
    stmt->name = consume(TokenKind::Name, "expected function name").lexeme;
    ExprPtr target = Expr::make(ExprKind::Name, previous().loc);
    target->text = stmt->name;
    bool is_method = false;
    for (;;) {
        bool colon = false;
        if (match(TokenKind::Dot)) {
            colon = false;
        } else if (match(TokenKind::Colon)) {
            colon = true;
            is_method = true;
        } else {
            break;
        }
        Token field = consume(TokenKind::Name, "expected field name");
        auto idx = Expr::make(ExprKind::Index, field.loc);
        idx->object = std::move(target);
        idx->key = Expr::make(ExprKind::String, field.loc);
        idx->key->text = field.lexeme;
        target = std::move(idx);
        stmt->name += (colon ? ":" : ".") + field.lexeme;
        if (colon) break;
    }
    stmt->targets.push_back(std::move(target));
    stmt->function = std::make_unique<FunctionBody>();
    stmt->function->name = stmt->name;
    stmt->function->id = next_function_id_++;
    stmt->function->loc = loc;
    parse_function_body(*stmt->function, is_method);
    if (chunk_) chunk_->functions.push_back(stmt->function.get());
    return stmt;
}

StmtPtr Parser::parse_return() {
    auto stmt = Stmt::make(StmtKind::Return, peek().loc);
    advance();
    if (!check(TokenKind::Eof) && !check(TokenKind::End) && !check(TokenKind::Else) &&
        !check(TokenKind::Elseif) && !check(TokenKind::Until) && !check(TokenKind::Semi)) {
        stmt->values = parse_expr_list();
    }
    return stmt;
}

StmtPtr Parser::parse_do() {
    auto stmt = Stmt::make(StmtKind::Do, previous().loc);
    stmt->body = parse_block();
    consume(TokenKind::End, "expected 'end'");
    return stmt;
}

StmtPtr Parser::parse_goto() {
    auto stmt = Stmt::make(StmtKind::Goto, previous().loc);
    stmt->name = consume(TokenKind::Name, "expected label name").lexeme;
    return stmt;
}

StmtPtr Parser::parse_label() {
    auto stmt = Stmt::make(StmtKind::Label, previous().loc);
    stmt->name = consume(TokenKind::Name, "expected label name").lexeme;
    consume(TokenKind::DbColon, "expected '::'");
    return stmt;
}

StmtPtr Parser::parse_expr_statement() {
    SourceLoc loc = peek().loc;
    ExprPtr first = parse_prefix();
    if (first->kind == ExprKind::Call && !check(TokenKind::Assign) && !check(TokenKind::Comma)) {
        auto stmt = Stmt::make(StmtKind::Call, loc);
        stmt->expr = std::move(first);
        return stmt;
    }
    auto stmt = Stmt::make(StmtKind::Assign, loc);
    stmt->targets.push_back(std::move(first));
    while (match(TokenKind::Comma)) stmt->targets.push_back(parse_prefix());
    consume(TokenKind::Assign, "expected assignment or call");
    stmt->values = parse_expr_list();
    return stmt;
}

ExprPtr Parser::parse_expression() { return parse_subexpr(0); }

ExprPtr Parser::parse_subexpr(int limit) {
    ExprPtr expr;
    SourceLoc loc = peek().loc;
    if (match(TokenKind::Not) || match(TokenKind::Minus) || match(TokenKind::Hash) ||
        match(TokenKind::Tilde)) {
        auto node = Expr::make(ExprKind::Unary, previous().loc);
        if (previous().kind == TokenKind::Minus) node->unary_op = UnaryOp::Neg;
        else if (previous().kind == TokenKind::Not) node->unary_op = UnaryOp::Not;
        else if (previous().kind == TokenKind::Hash) node->unary_op = UnaryOp::Len;
        else node->unary_op = UnaryOp::BNot;
        node->left = parse_subexpr(kUnaryPriority);
        expr = std::move(node);
    } else {
        expr = parse_simple();
    }

    for (;;) {
        BinaryOp op;
        Priority pri{};
        if (!get_binop(peek().kind, op, pri) || pri.left <= limit) break;
        advance();
        auto node = Expr::make(ExprKind::Binary, peek().loc);
        node->loc = previous().loc;
        node->binary_op = op;
        node->left = std::move(expr);
        node->right = parse_subexpr(pri.right);
        expr = std::move(node);
    }
    (void)loc;
    return expr;
}

ExprPtr Parser::parse_simple() {
    if (check(TokenKind::Integer) || check(TokenKind::Float) || check(TokenKind::String) ||
        check(TokenKind::Nil) || check(TokenKind::True) || check(TokenKind::False) ||
        check(TokenKind::Dots) || check(TokenKind::LBrace) || check(TokenKind::Function)) {
        return parse_primary();
    }
    return parse_prefix();
}

ExprPtr Parser::parse_prefix() {
    ExprPtr expr = parse_primary();
    for (;;) {
        if (match(TokenKind::Dot)) {
            auto node = Expr::make(ExprKind::Index, previous().loc);
            node->object = std::move(expr);
            Token name = consume(TokenKind::Name, "expected field name");
            node->key = Expr::make(ExprKind::String, name.loc);
            node->key->text = name.lexeme;
            expr = std::move(node);
        } else if (match(TokenKind::LBracket)) {
            auto node = Expr::make(ExprKind::Index, previous().loc);
            node->object = std::move(expr);
            node->key = parse_expression();
            consume(TokenKind::RBracket, "expected ']'");
            expr = std::move(node);
        } else if (match(TokenKind::Colon)) {
            Token name = consume(TokenKind::Name, "expected method name");
            auto call = Expr::make(ExprKind::Call, name.loc);
            call->method_call = true;
            call->object = std::move(expr);
            call->text = name.lexeme;
            call->args = parse_args();
            expr = std::move(call);
        } else if (check(TokenKind::LParen) || check(TokenKind::String) || check(TokenKind::LBrace)) {
            auto node = Expr::make(ExprKind::Call, peek().loc);
            node->callee = std::move(expr);
            node->args = parse_args();
            expr = std::move(node);
        } else {
            break;
        }
    }
    return expr;
}

ExprPtr Parser::parse_primary() {
    SourceLoc loc = peek().loc;
    if (match(TokenKind::Nil)) return Expr::make(ExprKind::Nil, loc);
    if (match(TokenKind::True) || match(TokenKind::False)) {
        auto expr = Expr::make(ExprKind::Bool, loc);
        expr->bool_value = previous().kind == TokenKind::True;
        return expr;
    }
    if (match(TokenKind::Integer)) {
        auto expr = Expr::make(ExprKind::Integer, loc);
        expr->integer_value = previous().integer;
        expr->number_value = previous().number;
        expr->text = previous().lexeme;
        return expr;
    }
    if (match(TokenKind::Float)) {
        auto expr = Expr::make(ExprKind::Float, loc);
        expr->number_value = previous().number;
        expr->text = previous().lexeme;
        return expr;
    }
    if (match(TokenKind::String)) {
        auto expr = Expr::make(ExprKind::String, loc);
        expr->text = previous().lexeme;
        return expr;
    }
    if (match(TokenKind::Dots)) return Expr::make(ExprKind::Vararg, loc);
    if (match(TokenKind::Name)) {
        auto expr = Expr::make(ExprKind::Name, loc);
        expr->text = previous().lexeme;
        return expr;
    }
    if (match(TokenKind::LParen)) {
        ExprPtr expr = parse_expression();
        consume(TokenKind::RParen, "expected ')'");
        return expr;
    }
    if (match(TokenKind::LBrace)) return parse_table();
    if (match(TokenKind::Function)) return parse_function_expr(loc);
    error("expected expression");
}

ExprPtr Parser::parse_table() {
    auto expr = Expr::make(ExprKind::Table, previous().loc);
    int array_index = 1;
    while (!check(TokenKind::RBrace) && !check(TokenKind::Eof)) {
        TableField field;
        if (match(TokenKind::LBracket)) {
            field.key = parse_expression();
            consume(TokenKind::RBracket, "expected ']'");
            consume(TokenKind::Assign, "expected '='");
            field.value = parse_expression();
        } else if (check(TokenKind::Name) && tokens_[index_ + 1].kind == TokenKind::Assign) {
            Token name = advance();
            consume(TokenKind::Assign, "expected '='");
            field.key = Expr::make(ExprKind::String, name.loc);
            field.key->text = name.lexeme;
            field.value = parse_expression();
        } else {
            field.key = Expr::make(ExprKind::Integer, peek().loc);
            field.key->integer_value = array_index++;
            field.value = parse_expression();
        }
        expr->fields.push_back(std::move(field));
        if (!match(TokenKind::Comma) && !match(TokenKind::Semi)) break;
    }
    consume(TokenKind::RBrace, "expected '}'");
    return expr;
}

ExprPtr Parser::parse_function_expr(SourceLoc loc, std::string name, bool is_method) {
    auto expr = Expr::make(ExprKind::Function, loc);
    expr->function = std::make_unique<FunctionBody>();
    expr->function->name = std::move(name);
    expr->function->id = next_function_id_++;
    expr->function->loc = loc;
    parse_function_body(*expr->function, is_method);
    if (chunk_) chunk_->functions.push_back(expr->function.get());
    return expr;
}

std::vector<ExprPtr> Parser::parse_expr_list() {
    std::vector<ExprPtr> values;
    values.push_back(parse_expression());
    while (match(TokenKind::Comma)) values.push_back(parse_expression());
    return values;
}

std::vector<ExprPtr> Parser::parse_args() {
    std::vector<ExprPtr> args;
    if (match(TokenKind::String)) {
        auto expr = Expr::make(ExprKind::String, previous().loc);
        expr->text = previous().lexeme;
        args.push_back(std::move(expr));
        return args;
    }
    if (match(TokenKind::LBrace)) {
        args.push_back(parse_table());
        return args;
    }
    consume(TokenKind::LParen, "expected function arguments");
    if (!check(TokenKind::RParen)) args = parse_expr_list();
    consume(TokenKind::RParen, "expected ')'");
    return args;
}

}  // namespace luacvt
