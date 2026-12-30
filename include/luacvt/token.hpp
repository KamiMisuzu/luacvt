#pragma once

#include "luacvt/common.hpp"

#include <cstdint>
#include <string>

namespace luacvt {

enum class TokenKind {
    Eof,
    Name,
    Integer,
    Float,
    String,

    And, Break, Do, Else, Elseif, End, False, For, Function,
    Goto, If, In, Local, Nil, Not, Or, Repeat, Return, Then,
    True, Until, While,

    Plus, Minus, Star, Slash, IDiv, Percent, Caret, Hash,
    Amp, Pipe, Tilde, Shl, Shr,
    Eq, Ne, Lt, Le, Gt, Ge,
    Assign,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    Semi, Colon, DbColon, Comma, Dot, Concat, Dots
};

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string lexeme;
    std::int64_t integer = 0;
    double number = 0.0;
    SourceLoc loc;
};

const char* token_kind_name(TokenKind kind);

}  // namespace luacvt
