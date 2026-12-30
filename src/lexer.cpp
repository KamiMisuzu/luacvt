#include "luacvt/lexer.hpp"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace luacvt {

const char* token_kind_name(TokenKind kind) {
    switch (kind) {
        case TokenKind::Eof: return "eof";
        case TokenKind::Name: return "name";
        case TokenKind::Integer: return "integer";
        case TokenKind::Float: return "float";
        case TokenKind::String: return "string";
        case TokenKind::And: return "and";
        case TokenKind::Break: return "break";
        case TokenKind::Do: return "do";
        case TokenKind::Else: return "else";
        case TokenKind::Elseif: return "elseif";
        case TokenKind::End: return "end";
        case TokenKind::False: return "false";
        case TokenKind::For: return "for";
        case TokenKind::Function: return "function";
        case TokenKind::Goto: return "goto";
        case TokenKind::If: return "if";
        case TokenKind::In: return "in";
        case TokenKind::Local: return "local";
        case TokenKind::Nil: return "nil";
        case TokenKind::Not: return "not";
        case TokenKind::Or: return "or";
        case TokenKind::Repeat: return "repeat";
        case TokenKind::Return: return "return";
        case TokenKind::Then: return "then";
        case TokenKind::True: return "true";
        case TokenKind::Until: return "until";
        case TokenKind::While: return "while";
        case TokenKind::Plus: return "+";
        case TokenKind::Minus: return "-";
        case TokenKind::Star: return "*";
        case TokenKind::Slash: return "/";
        case TokenKind::IDiv: return "//";
        case TokenKind::Percent: return "%";
        case TokenKind::Caret: return "^";
        case TokenKind::Hash: return "#";
        case TokenKind::Amp: return "&";
        case TokenKind::Pipe: return "|";
        case TokenKind::Tilde: return "~";
        case TokenKind::Shl: return "<<";
        case TokenKind::Shr: return ">>";
        case TokenKind::Eq: return "==";
        case TokenKind::Ne: return "~=";
        case TokenKind::Lt: return "<";
        case TokenKind::Le: return "<=";
        case TokenKind::Gt: return ">";
        case TokenKind::Ge: return ">=";
        case TokenKind::Assign: return "=";
        case TokenKind::LParen: return "(";
        case TokenKind::RParen: return ")";
        case TokenKind::LBrace: return "{";
        case TokenKind::RBrace: return "}";
        case TokenKind::LBracket: return "[";
        case TokenKind::RBracket: return "]";
        case TokenKind::Semi: return ";";
        case TokenKind::Colon: return ":";
        case TokenKind::DbColon: return "::";
        case TokenKind::Comma: return ",";
        case TokenKind::Dot: return ".";
        case TokenKind::Concat: return "..";
        case TokenKind::Dots: return "...";
    }
    return "unknown";
}

Lexer::Lexer(std::string source) : source_(std::move(source)) {
    if (source_.size() >= 3 &&
        static_cast<unsigned char>(source_[0]) == 0xEF &&
        static_cast<unsigned char>(source_[1]) == 0xBB &&
        static_cast<unsigned char>(source_[2]) == 0xBF) {
        index_ = 3;
    }
    if (index_ + 1 < source_.size() && source_[index_] == '#' && source_[index_ + 1] == '!') {
        while (index_ < source_.size() && source_[index_] != '\n') {
            ++index_;
        }
    }
}

char Lexer::peek() const {
    return index_ < source_.size() ? source_[index_] : '\0';
}

char Lexer::peek_next() const {
    return index_ + 1 < source_.size() ? source_[index_ + 1] : '\0';
}

char Lexer::advance() {
    char c = peek();
    if (c == '\0') return c;
    ++index_;
    if (c == '\n') {
        ++loc_.line;
        loc_.column = 1;
    } else {
        ++loc_.column;
    }
    return c;
}

bool Lexer::match(char expected) {
    if (peek() != expected) return false;
    advance();
    return true;
}

void Lexer::error(const std::string& message) const {
    throw CompileError(token_start_, message);
}

Token Lexer::make(TokenKind kind, std::string lexeme) {
    Token tok;
    tok.kind = kind;
    tok.lexeme = std::move(lexeme);
    tok.loc = token_start_;
    return tok;
}

int Lexer::skip_sep() {
    int count = 0;
    char s = peek();
    advance();
    while (peek() == '=') {
        advance();
        ++count;
    }
    if (peek() == s) return count + 2;
    return count == 0 ? 1 : 0;
}

void Lexer::skip_trivia() {
    for (;;) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v') {
            advance();
            continue;
        }
        if (c == '-' && peek_next() == '-') {
            advance();
            advance();
            token_start_ = loc_;
            if (peek() == '[') {
                size_t save_index = index_;
                SourceLoc save_loc = loc_;
                int sep = skip_sep();
                if (sep >= 2) {
                    lex_long_string(sep, true);
                    continue;
                }
                index_ = save_index;
                loc_ = save_loc;
            }
            while (peek() != '\0' && peek() != '\n') advance();
            continue;
        }
        break;
    }
}

static bool ident_start(unsigned char c) {
    return std::isalpha(c) || c == '_' || c >= 0x80;
}

static bool ident_continue(unsigned char c) {
    return std::isalnum(c) || c == '_' || c >= 0x80;
}

Token Lexer::lex_name_or_keyword() {
    std::string text;
    while (ident_continue(static_cast<unsigned char>(peek()))) {
        text.push_back(advance());
    }
    static const std::unordered_map<std::string, TokenKind> keywords = {
        {"and", TokenKind::And}, {"break", TokenKind::Break}, {"do", TokenKind::Do},
        {"else", TokenKind::Else}, {"elseif", TokenKind::Elseif}, {"end", TokenKind::End},
        {"false", TokenKind::False}, {"for", TokenKind::For}, {"function", TokenKind::Function},
        {"goto", TokenKind::Goto}, {"if", TokenKind::If}, {"in", TokenKind::In},
        {"local", TokenKind::Local}, {"nil", TokenKind::Nil}, {"not", TokenKind::Not},
        {"or", TokenKind::Or}, {"repeat", TokenKind::Repeat}, {"return", TokenKind::Return},
        {"then", TokenKind::Then}, {"true", TokenKind::True}, {"until", TokenKind::Until},
        {"while", TokenKind::While},
    };
    auto it = keywords.find(text);
    if (it != keywords.end()) return make(it->second, text);
    return make(TokenKind::Name, text);
}

Token Lexer::lex_number() {
    std::string text;
    bool is_hex = false;
    bool is_float = false;
    if (peek() == '.') {
        is_float = true;
        text.push_back(advance());
    } else if (peek() == '0' && (peek_next() == 'x' || peek_next() == 'X')) {
        is_hex = true;
        text.push_back(advance());
        text.push_back(advance());
    }
    auto is_digit = [&](char ch) {
        return is_hex ? std::isxdigit(static_cast<unsigned char>(ch))
                      : std::isdigit(static_cast<unsigned char>(ch));
    };
    while (is_digit(peek())) text.push_back(advance());
    if (peek() == '.' && peek_next() != '.') {
        is_float = true;
        text.push_back(advance());
        while (is_digit(peek())) text.push_back(advance());
    }
    char exp = is_hex ? 'P' : 'E';
    if (peek() == exp || peek() == static_cast<char>(exp + 32)) {
        is_float = true;
        text.push_back(advance());
        if (peek() == '+' || peek() == '-') text.push_back(advance());
        while (std::isdigit(static_cast<unsigned char>(peek()))) text.push_back(advance());
    }
    if (std::isalpha(static_cast<unsigned char>(peek()))) {
        error("malformed number");
    }
    Token tok = make(is_float ? TokenKind::Float : TokenKind::Integer, text);
    if (is_float) {
        tok.number = std::strtod(text.c_str(), nullptr);
    } else if (is_hex) {
        tok.integer = static_cast<std::int64_t>(std::strtoull(text.c_str(), nullptr, 16));
        tok.number = static_cast<double>(tok.integer);
    } else {
        tok.integer = static_cast<std::int64_t>(std::strtoll(text.c_str(), nullptr, 10));
        tok.number = static_cast<double>(tok.integer);
    }
    return tok;
}

Token Lexer::lex_number_from_dot() {
    --index_;
    --loc_.column;
    return lex_number();
}

int Lexer::read_hex_escape() {
    auto hex = [&](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    advance();
    int h1 = hex(advance());
    int h2 = hex(advance());
    if (h1 < 0 || h2 < 0) error("hexadecimal digit expected");
    return (h1 << 4) | h2;
}

std::string Lexer::read_utf8_escape() {
    advance();
    if (peek() != '{') error("missing '{'");
    advance();
    unsigned long cp = 0;
    int digits = 0;
    while (std::isxdigit(static_cast<unsigned char>(peek()))) {
        char c = advance();
        int v = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
              : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10;
        cp = (cp << 4) | static_cast<unsigned long>(v);
        ++digits;
    }
    if (digits == 0 || peek() != '}') error("invalid UTF-8 escape");
    advance();
    std::string out;
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

Token Lexer::lex_string(char quote) {
    std::string value;
    advance();
    while (peek() != '\0' && peek() != quote) {
        char c = advance();
        if (c == '\n' || c == '\r') error("unfinished string");
        if (c != '\\') {
            value.push_back(c);
            continue;
        }
        char e = peek();
        switch (e) {
            case 'a': advance(); value.push_back('\a'); break;
            case 'b': advance(); value.push_back('\b'); break;
            case 'f': advance(); value.push_back('\f'); break;
            case 'n': advance(); value.push_back('\n'); break;
            case 'r': advance(); value.push_back('\r'); break;
            case 't': advance(); value.push_back('\t'); break;
            case 'v': advance(); value.push_back('\v'); break;
            case '\\': advance(); value.push_back('\\'); break;
            case '\'': advance(); value.push_back('\''); break;
            case '"': advance(); value.push_back('"'); break;
            case '\n':
            case '\r': advance(); value.push_back('\n'); break;
            case 'x': value.push_back(static_cast<char>(read_hex_escape())); break;
            case 'u': value += read_utf8_escape(); break;
            case 'z':
                advance();
                while (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r' ||
                       peek() == '\f' || peek() == '\v') {
                    advance();
                }
                break;
            default:
                if (std::isdigit(static_cast<unsigned char>(e))) {
                    int r = 0;
                    for (int i = 0; i < 3 && std::isdigit(static_cast<unsigned char>(peek())); ++i) {
                        r = 10 * r + (advance() - '0');
                    }
                    if (r > 255) error("decimal escape too large");
                    value.push_back(static_cast<char>(r));
                } else {
                    error("invalid escape sequence");
                }
                break;
        }
    }
    if (peek() != quote) error("unfinished string");
    advance();
    return make(TokenKind::String, value);
}

Token Lexer::lex_long_string(int sep, bool comment) {
    advance();  // second '[' or first extra after skip_sep already consumed first bracket sequence's last char?
    // skip_sep leaves the second '[' unconsumed? In our skip_sep we do NOT consume the closing bracket.
    // After skip_sep, peek() is '[' or ']'. Consume it.
    if (peek() == '\n') advance();
    std::string value;
    while (peek() != '\0') {
        if (peek() == ']') {
            size_t save_index = index_;
            SourceLoc save_loc = loc_;
            int got = skip_sep();
            if (got == sep) {
                advance();
                if (comment) return make(TokenKind::Eof);
                return make(TokenKind::String, value);
            }
            index_ = save_index;
            loc_ = save_loc;
        }
        value.push_back(advance());
    }
    error(comment ? "unfinished long comment" : "unfinished long string");
}

Token Lexer::next() {
    skip_trivia();
    token_start_ = loc_;
    char c = peek();
    if (c == '\0') return make(TokenKind::Eof);
    if (ident_start(static_cast<unsigned char>(c))) return lex_name_or_keyword();
    if (std::isdigit(static_cast<unsigned char>(c))) return lex_number();
    if (c == '\'' || c == '"') return lex_string(c);
    if (c == '[') {
        size_t save_index = index_;
        SourceLoc save_loc = loc_;
        int sep = skip_sep();
        if (sep >= 2) return lex_long_string(sep, false);
        if (sep == 0) error("invalid long string delimiter");
        index_ = save_index;
        loc_ = save_loc;
    }

    advance();
    switch (c) {
        case '+': return make(TokenKind::Plus, "+");
        case '-': return make(TokenKind::Minus, "-");
        case '*': return make(TokenKind::Star, "*");
        case '%': return make(TokenKind::Percent, "%");
        case '^': return make(TokenKind::Caret, "^");
        case '#': return make(TokenKind::Hash, "#");
        case '&': return make(TokenKind::Amp, "&");
        case '|': return make(TokenKind::Pipe, "|");
        case '(': return make(TokenKind::LParen, "(");
        case ')': return make(TokenKind::RParen, ")");
        case '{': return make(TokenKind::LBrace, "{");
        case '}': return make(TokenKind::RBrace, "}");
        case '[': return make(TokenKind::LBracket, "[");
        case ']': return make(TokenKind::RBracket, "]");
        case ';': return make(TokenKind::Semi, ";");
        case ',': return make(TokenKind::Comma, ",");
        case '/':
            if (match('/')) return make(TokenKind::IDiv, "//");
            return make(TokenKind::Slash, "/");
        case ':':
            if (match(':')) return make(TokenKind::DbColon, "::");
            return make(TokenKind::Colon, ":");
        case '=':
            if (match('=')) return make(TokenKind::Eq, "==");
            return make(TokenKind::Assign, "=");
        case '~':
            if (match('=')) return make(TokenKind::Ne, "~=");
            return make(TokenKind::Tilde, "~");
        case '<':
            if (match('=')) return make(TokenKind::Le, "<=");
            if (match('<')) return make(TokenKind::Shl, "<<");
            return make(TokenKind::Lt, "<");
        case '>':
            if (match('=')) return make(TokenKind::Ge, ">=");
            if (match('>')) return make(TokenKind::Shr, ">>");
            return make(TokenKind::Gt, ">");
        case '.':
            if (match('.')) {
                if (match('.')) return make(TokenKind::Dots, "...");
                return make(TokenKind::Concat, "..");
            }
            if (std::isdigit(static_cast<unsigned char>(peek()))) return lex_number_from_dot();
            return make(TokenKind::Dot, ".");
        default:
            {
                unsigned char uc = static_cast<unsigned char>(c);
                if (uc >= 32 && uc < 127) {
                    error(std::string("unexpected character '") + c + "'");
                }
                char buf[48];
                std::snprintf(buf, sizeof(buf), "unexpected character 0x%02X", uc);
                error(buf);
            }
    }
}

std::vector<Token> Lexer::tokenize_all() {
    std::vector<Token> tokens;
    for (;;) {
        Token tok = next();
        tokens.push_back(tok);
        if (tok.kind == TokenKind::Eof) break;
    }
    return tokens;
}

}  // namespace luacvt
