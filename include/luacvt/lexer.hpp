#pragma once

#include "luacvt/token.hpp"

#include <string>
#include <vector>

namespace luacvt {

class Lexer {
public:
    explicit Lexer(std::string source);

    Token next();
    std::vector<Token> tokenize_all();

private:
    char peek() const;
    char peek_next() const;
    char advance();
    bool match(char expected);
    void skip_trivia();
    Token make(TokenKind kind, std::string lexeme = {});
    Token lex_name_or_keyword();
    Token lex_number();
    Token lex_number_from_dot();
    Token lex_string(char quote);
    int skip_sep();
    Token lex_long_string(int sep, bool comment);
    int read_hex_escape();
    std::string read_utf8_escape();
    [[noreturn]] void error(const std::string& message) const;

    std::string source_;
    size_t index_ = 0;
    SourceLoc loc_{};
    SourceLoc token_start_{};
};

}  // namespace luacvt
