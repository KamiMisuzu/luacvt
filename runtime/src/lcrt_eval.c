#include "lcrt_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    TK_EOF, TK_NAME, TK_NUMBER, TK_STRING, TK_NIL, TK_TRUE, TK_FALSE,
    TK_AND, TK_OR, TK_NOT, TK_IF, TK_THEN, TK_ELSEIF, TK_ELSE, TK_END,
    TK_WHILE, TK_DO, TK_REPEAT, TK_UNTIL, TK_FOR, TK_IN, TK_FUNCTION,
    TK_LOCAL, TK_RETURN, TK_BREAK, TK_GOTO, TK_FUNCTION_NAME,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_IDIV, TK_PERCENT, TK_CARET,
    TK_EQ, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE, TK_ASSIGN,
    TK_CONCAT, TK_DOTS, TK_DOT, TK_COLON, TK_COMMA, TK_SEMI,
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACK, TK_RBRACK,
    TK_BAND, TK_BOR, TK_BXOR, TK_SHL, TK_SHR, TK_BNOT, TK_LEN, TK_DBCOLON
} Tok;

typedef struct {
    Tok kind;
    const char* start;
    int len;
    double n;
    long long i;
    int is_int;
    int line;
} Token;

typedef struct EvalNode EvalNode;
typedef struct EvalStmt EvalStmt;

typedef enum {
    EX_NIL, EX_BOOL, EX_INT, EX_FLOAT, EX_STR, EX_NAME, EX_UNARY, EX_BINARY,
    EX_CALL, EX_INDEX, EX_TABLE, EX_FUNC, EX_VARARG
} ExKind;

typedef enum {
    ST_LOCAL, ST_ASSIGN, ST_CALL, ST_IF, ST_WHILE, ST_REPEAT, ST_FORNUM,
    ST_FORIN, ST_FUNC, ST_RETURN, ST_BREAK, ST_DO, ST_GOTO, ST_LABEL
} StKind;

struct EvalNode {
    ExKind kind;
    int line;
    int op;
    int is_int;
    long long i;
    double n;
    int b;
    char* text;
    EvalNode* left;
    EvalNode* right;
    EvalNode* callee;
    EvalNode* object;
    EvalNode* key;
    EvalNode** args;
    int nargs;
    EvalNode** keys;
    EvalNode** vals;
    int nfields;
    char** params;
    int nparams;
    int is_vararg;
    int is_method;
    EvalStmt** body;
    int nbody;
};

struct EvalStmt {
    StKind kind;
    int line;
    char** names;
    int nnames;
    EvalNode** targets;
    int ntargets;
    EvalNode** values;
    int nvalues;
    EvalNode* expr;
    EvalNode* expr2;
    EvalNode* expr3;
    EvalStmt** body;
    int nbody;
    EvalStmt** else_body;
    int nelse;
    EvalNode** elif_cond;
    EvalStmt*** elif_body;
    int* elif_n;
    int nelif;
    char* name;
    EvalNode* func;
};

typedef struct {
    const char* src;
    const char* p;
    int line;
    Token tok;
    LcrtState* S;
} Parser;

typedef struct {
    char* name;
    LcrtValue v;
    int is_const;
} EvalLocal;

typedef struct EvalFrame EvalFrame;
struct EvalFrame {
    EvalLocal* locals;
    int nlocals;
    int scap;
    EvalFrame* parent;
    LcrtValue* varargs;
    int nvarargs;
};

static void* emalloc(size_t n) {
    void* p = malloc(n ? n : 1);
    if (!p) {
        fprintf(stderr, "lcrt: out of memory\n");
        exit(1);
    }
    return p;
}

static char* estrndup(const char* s, int n) {
    char* o = (char*)emalloc((size_t)n + 1);
    memcpy(o, s, (size_t)n);
    o[n] = 0;
    return o;
}

static void skip(Parser* P) {
    for (;;) {
        while (*P->p == ' ' || *P->p == '\t' || *P->p == '\r') P->p++;
        if (*P->p == '\n') {
            P->line++;
            P->p++;
            continue;
        }
        if (P->p[0] == '-' && P->p[1] == '-') {
            P->p += 2;
            if (P->p[0] == '[' && P->p[1] == '[') {
                P->p += 2;
                while (*P->p && !(P->p[0] == ']' && P->p[1] == ']')) {
                    if (*P->p == '\n') P->line++;
                    P->p++;
                }
                if (*P->p) P->p += 2;
            } else {
                while (*P->p && *P->p != '\n') P->p++;
            }
            continue;
        }
        break;
    }
}

static int is_name1(int c) { return isalpha(c) || c == '_' || (unsigned char)c >= 0x80; }
static int is_name(int c) { return isalnum(c) || c == '_' || (unsigned char)c >= 0x80; }

static void lex(Parser* P) {
    skip(P);
    Token* t = &P->tok;
    t->start = P->p;
    t->line = P->line;
    t->len = 0;
    t->is_int = 0;
    if (!*P->p) {
        t->kind = TK_EOF;
        return;
    }
    unsigned char c = (unsigned char)*P->p;
    if (is_name1(c)) {
        const char* s = P->p++;
        while (is_name((unsigned char)*P->p)) P->p++;
        t->len = (int)(P->p - s);
        t->kind = TK_NAME;
        if (t->len == 3 && !memcmp(s, "and", 3)) t->kind = TK_AND;
        else if (t->len == 2 && !memcmp(s, "or", 2)) t->kind = TK_OR;
        else if (t->len == 3 && !memcmp(s, "not", 3)) t->kind = TK_NOT;
        else if (t->len == 2 && !memcmp(s, "if", 2)) t->kind = TK_IF;
        else if (t->len == 4 && !memcmp(s, "then", 4)) t->kind = TK_THEN;
        else if (t->len == 6 && !memcmp(s, "elseif", 6)) t->kind = TK_ELSEIF;
        else if (t->len == 4 && !memcmp(s, "else", 4)) t->kind = TK_ELSE;
        else if (t->len == 3 && !memcmp(s, "end", 3)) t->kind = TK_END;
        else if (t->len == 5 && !memcmp(s, "while", 5)) t->kind = TK_WHILE;
        else if (t->len == 2 && !memcmp(s, "do", 2)) t->kind = TK_DO;
        else if (t->len == 6 && !memcmp(s, "repeat", 6)) t->kind = TK_REPEAT;
        else if (t->len == 5 && !memcmp(s, "until", 5)) t->kind = TK_UNTIL;
        else if (t->len == 3 && !memcmp(s, "for", 3)) t->kind = TK_FOR;
        else if (t->len == 2 && !memcmp(s, "in", 2)) t->kind = TK_IN;
        else if (t->len == 8 && !memcmp(s, "function", 8)) t->kind = TK_FUNCTION;
        else if (t->len == 5 && !memcmp(s, "local", 5)) t->kind = TK_LOCAL;
        else if (t->len == 6 && !memcmp(s, "return", 6)) t->kind = TK_RETURN;
        else if (t->len == 5 && !memcmp(s, "break", 5)) t->kind = TK_BREAK;
        else if (t->len == 4 && !memcmp(s, "goto", 4)) t->kind = TK_GOTO;
        else if (t->len == 3 && !memcmp(s, "nil", 3)) t->kind = TK_NIL;
        else if (t->len == 4 && !memcmp(s, "true", 4)) t->kind = TK_TRUE;
        else if (t->len == 5 && !memcmp(s, "false", 5)) t->kind = TK_FALSE;
        return;
    }
    if (isdigit(c) || (c == '.' && isdigit((unsigned char)P->p[1]))) {
        char* end = NULL;
        t->n = strtod(P->p, &end);
        t->i = (long long)t->n;
        t->is_int = 1;
        if (end) {
            for (const char* s = P->p; s < end; ++s) {
                if (*s == '.' || *s == 'e' || *s == 'E') t->is_int = 0;
            }
        }
        if ((double)t->i != t->n) t->is_int = 0;
        if (end) P->p = end;
        t->kind = TK_NUMBER;
        return;
    }
    if (c == '"' || c == '\'') {
        char q = *P->p++;
        const char* s = P->p;
        while (*P->p && *P->p != q) {
            if (*P->p == '\\' && P->p[1]) P->p += 2;
            else P->p++;
        }
        t->start = s;
        t->len = (int)(P->p - s);
        if (*P->p == q) P->p++;
        t->kind = TK_STRING;
        return;
    }
    P->p++;
    t->len = 1;
    switch (c) {
        case '+': t->kind = TK_PLUS; return;
        case '-': t->kind = TK_MINUS; return;
        case '*': t->kind = TK_STAR; return;
        case '/':
            if (*P->p == '/') { P->p++; t->kind = TK_IDIV; }
            else t->kind = TK_SLASH;
            return;
        case '%': t->kind = TK_PERCENT; return;
        case '^': t->kind = TK_CARET; return;
        case '#': t->kind = TK_LEN; return;
        case '&': t->kind = TK_BAND; return;
        case '|': t->kind = TK_BOR; return;
        case '=':
            if (*P->p == '=') { P->p++; t->kind = TK_EQ; }
            else t->kind = TK_ASSIGN;
            return;
        case '~':
            if (*P->p == '=') { P->p++; t->kind = TK_NE; }
            else t->kind = TK_BNOT;
            return;
        case '<':
            if (*P->p == '=') { P->p++; t->kind = TK_LE; }
            else if (*P->p == '<') { P->p++; t->kind = TK_SHL; }
            else t->kind = TK_LT;
            return;
        case '>':
            if (*P->p == '=') { P->p++; t->kind = TK_GE; }
            else if (*P->p == '>') { P->p++; t->kind = TK_SHR; }
            else t->kind = TK_GT;
            return;
        case '.':
            if (*P->p == '.') {
                P->p++;
                if (*P->p == '.') { P->p++; t->kind = TK_DOTS; }
                else t->kind = TK_CONCAT;
            } else t->kind = TK_DOT;
            return;
        case ':':
            if (*P->p == ':') { P->p++; t->kind = TK_DBCOLON; }
            else t->kind = TK_COLON;
            return;
        case ',': t->kind = TK_COMMA; return;
        case ';': t->kind = TK_SEMI; return;
        case '(': t->kind = TK_LPAREN; return;
        case ')': t->kind = TK_RPAREN; return;
        case '{': t->kind = TK_LBRACE; return;
        case '}': t->kind = TK_RBRACE; return;
        case '[': t->kind = TK_LBRACK; return;
        case ']': t->kind = TK_RBRACK; return;
        default:
            lcrt_error(P->S, "invalid syntax in loaded chunk");
    }
}

static int tok_accept(Parser* P, Tok k) {
    if (P->tok.kind == k) {
        lex(P);
        return 1;
    }
    return 0;
}

static void expect(Parser* P, Tok k, const char* msg) {
    if (!tok_accept(P, k)) lcrt_error(P->S, msg);
}

static EvalNode* new_expr(ExKind k, int line) {
    EvalNode* n = (EvalNode*)emalloc(sizeof(EvalNode));
    memset(n, 0, sizeof(*n));
    n->kind = k;
    n->line = line;
    return n;
}

static EvalStmt* new_stmt(StKind k, int line) {
    EvalStmt* n = (EvalStmt*)emalloc(sizeof(EvalStmt));
    memset(n, 0, sizeof(*n));
    n->kind = k;
    n->line = line;
    return n;
}

static EvalNode* parse_expr(Parser* P);
static void parse_block(Parser* P, EvalStmt*** out, int* nout, int stop_until);

static char* tok_text(Token* t) { return estrndup(t->start, t->len); }

static char* parse_string_token(Token* t) {
    char* o = (char*)emalloc((size_t)t->len + 1);
    int n = 0;
    for (int i = 0; i < t->len; ++i) {
        if (t->start[i] == '\\' && i + 1 < t->len) {
            char c = t->start[++i];
            if (c == 'n') o[n++] = '\n';
            else if (c == 't') o[n++] = '\t';
            else if (c == 'r') o[n++] = '\r';
            else o[n++] = c;
        } else o[n++] = t->start[i];
    }
    o[n] = 0;
    return o;
}

static EvalNode* parse_prefix(Parser* P);
static EvalNode* parse_suffixed(Parser* P);

static void parse_func_body(Parser* P, EvalNode* fn, int is_method) {
    expect(P, TK_LPAREN, "expected '('");
    fn->is_method = is_method;
    if (is_method) {
        fn->params = (char**)emalloc(sizeof(char*));
        fn->params[0] = estrndup("self", 4);
        fn->nparams = 1;
    }
    if (P->tok.kind != TK_RPAREN) {
        for (;;) {
            if (tok_accept(P, TK_DOTS)) {
                fn->is_vararg = 1;
                break;
            }
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected parameter");
            fn->params = (char**)realloc(fn->params, sizeof(char*) * (size_t)(fn->nparams + 1));
            fn->params[fn->nparams++] = tok_text(&P->tok);
            lex(P);
            if (P->tok.kind == TK_LT) {
                lex(P);
                if (P->tok.kind == TK_NAME) lex(P);
                expect(P, TK_GT, "expected '>'");
            }
            if (!tok_accept(P, TK_COMMA)) break;
        }
    }
    expect(P, TK_RPAREN, "expected ')'");
    parse_block(P, &fn->body, &fn->nbody, 0);
    expect(P, TK_END, "expected 'end'");
}

static EvalNode* parse_simple(Parser* P) {
    int line = P->tok.line;
    if (tok_accept(P, TK_NIL)) return new_expr(EX_NIL, line);
    if (P->tok.kind == TK_TRUE || P->tok.kind == TK_FALSE) {
        EvalNode* n = new_expr(EX_BOOL, line);
        n->b = P->tok.kind == TK_TRUE;
        lex(P);
        return n;
    }
    if (P->tok.kind == TK_NUMBER) {
        EvalNode* n = new_expr(P->tok.is_int ? EX_INT : EX_FLOAT, line);
        n->i = P->tok.i;
        n->n = P->tok.n;
        lex(P);
        return n;
    }
    if (P->tok.kind == TK_STRING) {
        EvalNode* n = new_expr(EX_STR, line);
        n->text = parse_string_token(&P->tok);
        lex(P);
        return n;
    }
    if (tok_accept(P, TK_DOTS)) return new_expr(EX_VARARG, line);
    if (tok_accept(P, TK_LBRACE)) {
        EvalNode* n = new_expr(EX_TABLE, line);
        int cap = 0;
        while (P->tok.kind != TK_RBRACE && P->tok.kind != TK_EOF) {
            EvalNode* key = NULL;
            EvalNode* val;
            if (tok_accept(P, TK_LBRACK)) {
                key = parse_expr(P);
                expect(P, TK_RBRACK, "expected ']'");
                expect(P, TK_ASSIGN, "expected '='");
                val = parse_expr(P);
            } else if (P->tok.kind == TK_NAME) {
                Token save = P->tok;
                char* name = tok_text(&P->tok);
                lex(P);
                if (tok_accept(P, TK_ASSIGN)) {
                    key = new_expr(EX_STR, save.line);
                    key->text = name;
                    val = parse_expr(P);
                } else {
                    P->tok = save;
                    P->p = save.start;
                    P->line = save.line;
                    lex(P);
                    val = parse_expr(P);
                    free(name);
                }
            } else {
                val = parse_expr(P);
            }
            if (n->nfields >= cap) {
                cap = cap ? cap * 2 : 4;
                n->keys = (EvalNode**)realloc(n->keys, sizeof(EvalNode*) * (size_t)cap);
                n->vals = (EvalNode**)realloc(n->vals, sizeof(EvalNode*) * (size_t)cap);
            }
            n->keys[n->nfields] = key;
            n->vals[n->nfields] = val;
            n->nfields++;
            if (!tok_accept(P, TK_COMMA) && !tok_accept(P, TK_SEMI)) break;
        }
        expect(P, TK_RBRACE, "expected '}'");
        return n;
    }
    if (tok_accept(P, TK_FUNCTION)) {
        EvalNode* n = new_expr(EX_FUNC, line);
        parse_func_body(P, n, 0);
        return n;
    }
    return parse_suffixed(P);
}

static EvalNode* parse_primary(Parser* P) {
    if (P->tok.kind == TK_NAME) {
        EvalNode* n = new_expr(EX_NAME, P->tok.line);
        n->text = tok_text(&P->tok);
        lex(P);
        return n;
    }
    if (tok_accept(P, TK_LPAREN)) {
        EvalNode* n = parse_expr(P);
        expect(P, TK_RPAREN, "expected ')'");
        return n;
    }
    lcrt_error(P->S, "unexpected symbol in loaded chunk");
    return new_expr(EX_NIL, P->line);
}

static EvalNode* parse_suffixed(Parser* P) {
    EvalNode* n = parse_primary(P);
    for (;;) {
        if (tok_accept(P, TK_DOT)) {
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected field name");
            EvalNode* idx = new_expr(EX_INDEX, P->tok.line);
            idx->object = n;
            idx->key = new_expr(EX_STR, P->tok.line);
            idx->key->text = tok_text(&P->tok);
            lex(P);
            n = idx;
        } else if (tok_accept(P, TK_LBRACK)) {
            EvalNode* idx = new_expr(EX_INDEX, P->tok.line);
            idx->object = n;
            idx->key = parse_expr(P);
            expect(P, TK_RBRACK, "expected ']'");
            n = idx;
        } else if (tok_accept(P, TK_COLON)) {
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected method name");
            EvalNode* call = new_expr(EX_CALL, P->tok.line);
            call->object = n;
            call->text = tok_text(&P->tok);
            lex(P);
            expect(P, TK_LPAREN, "expected '('");
            int cap = 0;
            if (P->tok.kind != TK_RPAREN) {
                for (;;) {
                    if (call->nargs >= cap) {
                        cap = cap ? cap * 2 : 4;
                        call->args = (EvalNode**)realloc(call->args, sizeof(EvalNode*) * (size_t)cap);
                    }
                    call->args[call->nargs++] = parse_expr(P);
                    if (!tok_accept(P, TK_COMMA)) break;
                }
            }
            expect(P, TK_RPAREN, "expected ')'");
            n = call;
        } else if (P->tok.kind == TK_LPAREN || P->tok.kind == TK_STRING || P->tok.kind == TK_LBRACE) {
            EvalNode* call = new_expr(EX_CALL, P->tok.line);
            call->callee = n;
            int cap = 0;
            if (tok_accept(P, TK_LPAREN)) {
                if (P->tok.kind != TK_RPAREN) {
                    for (;;) {
                        if (call->nargs >= cap) {
                            cap = cap ? cap * 2 : 4;
                            call->args = (EvalNode**)realloc(call->args, sizeof(EvalNode*) * (size_t)cap);
                        }
                        call->args[call->nargs++] = parse_expr(P);
                        if (!tok_accept(P, TK_COMMA)) break;
                    }
                }
                expect(P, TK_RPAREN, "expected ')'");
            } else if (P->tok.kind == TK_STRING) {
                call->args = (EvalNode**)emalloc(sizeof(EvalNode*));
                call->args[0] = new_expr(EX_STR, P->tok.line);
                call->args[0]->text = parse_string_token(&P->tok);
                call->nargs = 1;
                lex(P);
            } else {
                call->args = (EvalNode**)emalloc(sizeof(EvalNode*));
                call->args[0] = parse_simple(P);
                call->nargs = 1;
            }
            n = call;
        } else break;
    }
    return n;
}

static int unary_op(Tok k) {
    if (k == TK_MINUS) return 1;
    if (k == TK_NOT) return 2;
    if (k == TK_LEN) return 3;
    if (k == TK_BNOT) return 4;
    return 0;
}

static EvalNode* parse_unary(Parser* P);

static int bin_prio(Tok k, int* left, int* right) {
    switch (k) {
        case TK_OR: *left = 1; *right = 1; return 1;
        case TK_AND: *left = 2; *right = 2; return 2;
        case TK_LT: case TK_LE: case TK_GT: case TK_GE: case TK_EQ: case TK_NE:
            *left = 3; *right = 3; return 3;
        case TK_BOR: *left = 4; *right = 4; return 4;
        case TK_BXOR: *left = 5; *right = 5; return 5;
        case TK_BAND: *left = 6; *right = 6; return 6;
        case TK_SHL: case TK_SHR: *left = 7; *right = 7; return 7;
        case TK_CONCAT: *left = 9; *right = 8; return 8;
        case TK_PLUS: case TK_MINUS: *left = 10; *right = 10; return 10;
        case TK_STAR: case TK_SLASH: case TK_IDIV: case TK_PERCENT: *left = 11; *right = 11; return 11;
        case TK_CARET: *left = 14; *right = 13; return 12;
        default: return 0;
    }
}

static EvalNode* parse_unary(Parser* P) {
    int op = unary_op(P->tok.kind);
    if (op) {
        int line = P->tok.line;
        lex(P);
        EvalNode* n = new_expr(EX_UNARY, line);
        n->op = op;
        n->left = parse_unary(P);
        return n;
    }
    return parse_simple(P);
}

static EvalNode* parse_bin(Parser* P, int minp) {
    EvalNode* left = parse_unary(P);
    for (;;) {
        int lp, rp;
        int p = bin_prio(P->tok.kind, &lp, &rp);
        if (!p || lp < minp) break;
        int op = P->tok.kind;
        int line = P->tok.line;
        lex(P);
        EvalNode* right = parse_bin(P, rp + 1);
        EvalNode* n = new_expr(EX_BINARY, line);
        n->op = op;
        n->left = left;
        n->right = right;
        left = n;
    }
    return left;
}

static EvalNode* parse_expr(Parser* P) { return parse_bin(P, 1); }

static int block_stop(Tok k, int stop_until) {
    return k == TK_EOF || k == TK_END || k == TK_ELSE || k == TK_ELSEIF || (stop_until && k == TK_UNTIL);
}

static void parse_block(Parser* P, EvalStmt*** out, int* nout, int stop_until) {
    int cap = 0;
    *out = NULL;
    *nout = 0;
    while (!block_stop(P->tok.kind, stop_until)) {
        EvalStmt* st = NULL;
        int line = P->tok.line;
        if (tok_accept(P, TK_SEMI)) continue;
        if (tok_accept(P, TK_LOCAL)) {
            if (tok_accept(P, TK_FUNCTION)) {
                st = new_stmt(ST_FUNC, line);
                if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected function name");
                st->name = tok_text(&P->tok);
                lex(P);
                st->func = new_expr(EX_FUNC, line);
                parse_func_body(P, st->func, 0);
            } else {
                st = new_stmt(ST_LOCAL, line);
                int capn = 0;
                do {
                    if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected local name");
                    if (st->nnames >= capn) {
                        capn = capn ? capn * 2 : 4;
                        st->names = (char**)realloc(st->names, sizeof(char*) * (size_t)capn);
                    }
                    st->names[st->nnames++] = tok_text(&P->tok);
                    lex(P);
                    if (tok_accept(P, TK_LT)) {
                        if (P->tok.kind == TK_NAME) lex(P);
                        expect(P, TK_GT, "expected '>'");
                    }
                } while (tok_accept(P, TK_COMMA));
                if (tok_accept(P, TK_ASSIGN)) {
                    int capv = 0;
                    do {
                        if (st->nvalues >= capv) {
                            capv = capv ? capv * 2 : 4;
                            st->values = (EvalNode**)realloc(st->values, sizeof(EvalNode*) * (size_t)capv);
                        }
                        st->values[st->nvalues++] = parse_expr(P);
                    } while (tok_accept(P, TK_COMMA));
                }
            }
        } else if (tok_accept(P, TK_IF)) {
            st = new_stmt(ST_IF, line);
            st->expr = parse_expr(P);
            expect(P, TK_THEN, "expected 'then'");
            parse_block(P, &st->body, &st->nbody, 0);
            while (tok_accept(P, TK_ELSEIF)) {
                st->elif_cond = (EvalNode**)realloc(st->elif_cond, sizeof(EvalNode*) * (size_t)(st->nelif + 1));
                st->elif_body = (EvalStmt***)realloc(st->elif_body, sizeof(EvalStmt**) * (size_t)(st->nelif + 1));
                st->elif_n = (int*)realloc(st->elif_n, sizeof(int) * (size_t)(st->nelif + 1));
                st->elif_cond[st->nelif] = parse_expr(P);
                expect(P, TK_THEN, "expected 'then'");
                parse_block(P, &st->elif_body[st->nelif], &st->elif_n[st->nelif], 0);
                st->nelif++;
            }
            if (tok_accept(P, TK_ELSE)) parse_block(P, &st->else_body, &st->nelse, 0);
            expect(P, TK_END, "expected 'end'");
        } else if (tok_accept(P, TK_WHILE)) {
            st = new_stmt(ST_WHILE, line);
            st->expr = parse_expr(P);
            expect(P, TK_DO, "expected 'do'");
            parse_block(P, &st->body, &st->nbody, 0);
            expect(P, TK_END, "expected 'end'");
        } else if (tok_accept(P, TK_REPEAT)) {
            st = new_stmt(ST_REPEAT, line);
            parse_block(P, &st->body, &st->nbody, 1);
            expect(P, TK_UNTIL, "expected 'until'");
            st->expr = parse_expr(P);
        } else if (tok_accept(P, TK_FOR)) {
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected loop variable");
            char* name = tok_text(&P->tok);
            lex(P);
            if (tok_accept(P, TK_ASSIGN)) {
                st = new_stmt(ST_FORNUM, line);
                st->name = name;
                st->expr = parse_expr(P);
                expect(P, TK_COMMA, "expected ','");
                st->expr2 = parse_expr(P);
                if (tok_accept(P, TK_COMMA)) st->expr3 = parse_expr(P);
                expect(P, TK_DO, "expected 'do'");
                parse_block(P, &st->body, &st->nbody, 0);
                expect(P, TK_END, "expected 'end'");
            } else {
                st = new_stmt(ST_FORIN, line);
                st->names = (char**)emalloc(sizeof(char*));
                st->names[0] = name;
                st->nnames = 1;
                while (tok_accept(P, TK_COMMA)) {
                    if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected name");
                    st->names = (char**)realloc(st->names, sizeof(char*) * (size_t)(st->nnames + 1));
                    st->names[st->nnames++] = tok_text(&P->tok);
                    lex(P);
                }
                expect(P, TK_IN, "expected 'in'");
                int capv = 0;
                do {
                    st->values = (EvalNode**)realloc(st->values, sizeof(EvalNode*) * (size_t)(st->nvalues + 1));
                    st->values[st->nvalues++] = parse_expr(P);
                    (void)capv;
                } while (tok_accept(P, TK_COMMA));
                expect(P, TK_DO, "expected 'do'");
                parse_block(P, &st->body, &st->nbody, 0);
                expect(P, TK_END, "expected 'end'");
            }
        } else if (tok_accept(P, TK_FUNCTION)) {
            st = new_stmt(ST_FUNC, line);
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected function name");
            EvalNode* target = new_expr(EX_NAME, P->tok.line);
            target->text = tok_text(&P->tok);
            lex(P);
            int method = 0;
            while (P->tok.kind == TK_DOT || P->tok.kind == TK_COLON) {
                int colon = P->tok.kind == TK_COLON;
                lex(P);
                if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected field name");
                EvalNode* idx = new_expr(EX_INDEX, P->tok.line);
                idx->object = target;
                idx->key = new_expr(EX_STR, P->tok.line);
                idx->key->text = tok_text(&P->tok);
                lex(P);
                target = idx;
                if (colon) {
                    method = 1;
                    break;
                }
            }
            st->targets = (EvalNode**)emalloc(sizeof(EvalNode*));
            st->targets[0] = target;
            st->ntargets = 1;
            st->func = new_expr(EX_FUNC, line);
            parse_func_body(P, st->func, method);
        } else if (tok_accept(P, TK_RETURN)) {
            st = new_stmt(ST_RETURN, line);
            if (!block_stop(P->tok.kind, stop_until) && P->tok.kind != TK_SEMI) {
                do {
                    st->values = (EvalNode**)realloc(st->values, sizeof(EvalNode*) * (size_t)(st->nvalues + 1));
                    st->values[st->nvalues++] = parse_expr(P);
                } while (tok_accept(P, TK_COMMA));
            }
        } else if (tok_accept(P, TK_BREAK)) {
            st = new_stmt(ST_BREAK, line);
        } else if (tok_accept(P, TK_DO)) {
            st = new_stmt(ST_DO, line);
            parse_block(P, &st->body, &st->nbody, 0);
            expect(P, TK_END, "expected 'end'");
        } else if (tok_accept(P, TK_GOTO)) {
            st = new_stmt(ST_GOTO, line);
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected label name");
            st->name = tok_text(&P->tok);
            lex(P);
        } else if (tok_accept(P, TK_DBCOLON)) {
            st = new_stmt(ST_LABEL, line);
            if (P->tok.kind != TK_NAME) lcrt_error(P->S, "expected label name");
            st->name = tok_text(&P->tok);
            lex(P);
            expect(P, TK_DBCOLON, "expected '::'");
        } else {
            EvalNode* first = parse_suffixed(P);
            if (P->tok.kind == TK_ASSIGN || P->tok.kind == TK_COMMA) {
                st = new_stmt(ST_ASSIGN, line);
                st->targets = (EvalNode**)emalloc(sizeof(EvalNode*));
                st->targets[0] = first;
                st->ntargets = 1;
                while (tok_accept(P, TK_COMMA)) {
                    st->targets = (EvalNode**)realloc(st->targets, sizeof(EvalNode*) * (size_t)(st->ntargets + 1));
                    st->targets[st->ntargets++] = parse_suffixed(P);
                }
                expect(P, TK_ASSIGN, "expected '='");
                do {
                    st->values = (EvalNode**)realloc(st->values, sizeof(EvalNode*) * (size_t)(st->nvalues + 1));
                    st->values[st->nvalues++] = parse_expr(P);
                } while (tok_accept(P, TK_COMMA));
            } else {
                st = new_stmt(ST_CALL, line);
                st->expr = first;
            }
        }
        tok_accept(P, TK_SEMI);
        if (*nout >= cap) {
            cap = cap ? cap * 2 : 8;
            *out = (EvalStmt**)realloc(*out, sizeof(EvalStmt*) * (size_t)cap);
        }
        (*out)[(*nout)++] = st;
    }
}

typedef struct {
    LcrtRet ret;
    int returning;
    int breaking;
    char* jumping;
} Exec;

static LcrtValue eval_expr(LcrtState* S, EvalFrame* F, EvalNode* n);
static LcrtRet eval_expr_ret(LcrtState* S, EvalFrame* F, EvalNode* n);
static Exec exec_block(LcrtState* S, EvalFrame* F, EvalStmt** body, int n);

static EvalLocal* find_local(EvalFrame* F, const char* name) {
    for (EvalFrame* f = F; f; f = f->parent) {
        for (int i = f->nlocals - 1; i >= 0; --i) {
            if (strcmp(f->locals[i].name, name) == 0) return &f->locals[i];
        }
    }
    return NULL;
}

static void add_local(EvalFrame* F, const char* name, LcrtValue v) {
    if (F->nlocals >= F->scap) {
        F->scap = F->scap ? F->scap * 2 : 8;
        F->locals = (EvalLocal*)realloc(F->locals, sizeof(EvalLocal) * (size_t)F->scap);
    }
    F->locals[F->nlocals].name = estrndup(name, (int)strlen(name));
    F->locals[F->nlocals].v = v;
    F->locals[F->nlocals].is_const = 0;
    F->nlocals++;
}

static LcrtRet call_value(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs) {
    return lcrt_call_ret(S, fn, args, nargs);
}

static LcrtValue eval_expr(LcrtState* S, EvalFrame* F, EvalNode* n) {
    return lcrt_first(eval_expr_ret(S, F, n));
}

static LcrtRet eval_expr_ret(LcrtState* S, EvalFrame* F, EvalNode* n) {
    lcrt_setline(S, n->line);
    switch (n->kind) {
        case EX_NIL: return lcrt_ret1(lcrt_nil());
        case EX_BOOL: return lcrt_ret1(lcrt_bool(n->b));
        case EX_INT: return lcrt_ret1(lcrt_integer(n->i));
        case EX_FLOAT: return lcrt_ret1(lcrt_float(n->n));
        case EX_STR: return lcrt_ret1(lcrt_string(S, n->text));
        case EX_NAME: {
            EvalLocal* loc = find_local(F, n->text);
            if (loc) return lcrt_ret1(loc->v);
            return lcrt_ret1(lcrt_getglobal(S, n->text));
        }
        case EX_VARARG: {
            LcrtRet r = lcrt_ret0();
            for (int i = 0; i < F->nvarargs && r.n < LCRT_MAXRET; ++i) r.v[r.n++] = F->varargs[i];
            return r;
        }
        case EX_UNARY: {
            LcrtValue a = eval_expr(S, F, n->left);
            if (n->op == 1) return lcrt_ret1(lcrt_neg(S, a));
            if (n->op == 2) return lcrt_ret1(lcrt_bool(!lcrt_truthy(a)));
            if (n->op == 3) return lcrt_ret1(lcrt_len(S, a));
            return lcrt_ret1(lcrt_bnot(S, a));
        }
        case EX_BINARY: {
            if (n->op == TK_AND) {
                LcrtValue a = eval_expr(S, F, n->left);
                if (!lcrt_truthy(a)) return lcrt_ret1(a);
                return lcrt_ret1(eval_expr(S, F, n->right));
            }
            if (n->op == TK_OR) {
                LcrtValue a = eval_expr(S, F, n->left);
                if (lcrt_truthy(a)) return lcrt_ret1(a);
                return lcrt_ret1(eval_expr(S, F, n->right));
            }
            LcrtValue a = eval_expr(S, F, n->left);
            LcrtValue b = eval_expr(S, F, n->right);
            switch (n->op) {
                case TK_PLUS: return lcrt_ret1(lcrt_add(S, a, b));
                case TK_MINUS: return lcrt_ret1(lcrt_sub(S, a, b));
                case TK_STAR: return lcrt_ret1(lcrt_mul(S, a, b));
                case TK_SLASH: return lcrt_ret1(lcrt_div(S, a, b));
                case TK_IDIV: return lcrt_ret1(lcrt_idiv(S, a, b));
                case TK_PERCENT: return lcrt_ret1(lcrt_mod(S, a, b));
                case TK_CARET: return lcrt_ret1(lcrt_pow(S, a, b));
                case TK_CONCAT: return lcrt_ret1(lcrt_concat(S, a, b));
                case TK_BAND: return lcrt_ret1(lcrt_band(S, a, b));
                case TK_BOR: return lcrt_ret1(lcrt_bor(S, a, b));
                case TK_BXOR: return lcrt_ret1(lcrt_bxor(S, a, b));
                case TK_SHL: return lcrt_ret1(lcrt_shl(S, a, b));
                case TK_SHR: return lcrt_ret1(lcrt_shr(S, a, b));
                case TK_EQ: return lcrt_ret1(lcrt_bool(lcrt_equal(S, a, b)));
                case TK_NE: return lcrt_ret1(lcrt_bool(!lcrt_equal(S, a, b)));
                case TK_LT: return lcrt_ret1(lcrt_lt(S, a, b));
                case TK_LE: return lcrt_ret1(lcrt_le(S, a, b));
                case TK_GT: return lcrt_ret1(lcrt_lt(S, b, a));
                case TK_GE: return lcrt_ret1(lcrt_le(S, b, a));
                default: return lcrt_ret1(lcrt_nil());
            }
        }
        case EX_INDEX:
            return lcrt_ret1(lcrt_gettable(S, eval_expr(S, F, n->object), eval_expr(S, F, n->key)));
        case EX_TABLE: {
            LcrtValue t = lcrt_newtable(S);
            int arr = 1;
            for (int i = 0; i < n->nfields; ++i) {
                LcrtValue v = eval_expr(S, F, n->vals[i]);
                if (n->keys[i]) lcrt_settable(S, t, eval_expr(S, F, n->keys[i]), v);
                else lcrt_settable(S, t, lcrt_integer(arr++), v);
            }
            return lcrt_ret1(t);
        }
        case EX_FUNC: {
            LcrtUpval* u = lcrt_upval_new(S, lcrt_nil());
            /* store node pointer in a userdata so the closure can recover it */
            LcrtValue box = lcrt_newuserdata(S, n, 0);
            u->v = box;
            LcrtUpval* ups[1] = {u};
            extern LcrtRet lcrt_eval_closure(LcrtState* S, LcrtValue* args, int nargs);
            return lcrt_ret1(lcrt_closure(S, lcrt_eval_closure, 1, ups));
        }
        case EX_CALL: {
            LcrtValue argv[LCRT_MAXRET];
            int nargs = 0;
            LcrtValue fn;
            if (n->object) {
                LcrtValue recv = eval_expr(S, F, n->object);
                fn = lcrt_gettable(S, recv, lcrt_string(S, n->text));
                argv[nargs++] = recv;
            } else {
                fn = eval_expr(S, F, n->callee);
            }
            for (int i = 0; i < n->nargs && nargs < LCRT_MAXRET; ++i) {
                if (i + 1 == n->nargs && (n->args[i]->kind == EX_CALL || n->args[i]->kind == EX_VARARG)) {
                    LcrtRet extra = eval_expr_ret(S, F, n->args[i]);
                    for (int k = 0; k < extra.n && nargs < LCRT_MAXRET; ++k) argv[nargs++] = extra.v[k];
                } else {
                    argv[nargs++] = eval_expr(S, F, n->args[i]);
                }
            }
            return call_value(S, fn, argv, nargs);
        }
    }
    return lcrt_ret1(lcrt_nil());
}

static void assign_target(LcrtState* S, EvalFrame* F, EvalNode* t, LcrtValue v) {
    if (t->kind == EX_NAME) {
        EvalLocal* loc = find_local(F, t->text);
        if (loc) loc->v = v;
        else lcrt_setglobal(S, t->text, v);
        return;
    }
    if (t->kind == EX_INDEX) {
        lcrt_settable(S, eval_expr(S, F, t->object), eval_expr(S, F, t->key), v);
        return;
    }
    lcrt_error(S, "invalid assignment target");
}

static Exec exec_stmt(LcrtState* S, EvalFrame* F, EvalStmt* st) {
    Exec e;
    memset(&e, 0, sizeof(e));
    lcrt_setline(S, st->line);
    switch (st->kind) {
        case ST_LOCAL: {
            LcrtValue vals[LCRT_MAXRET];
            int nv = 0;
            for (int i = 0; i < st->nvalues; ++i) {
                if (i + 1 == st->nvalues && (st->values[i]->kind == EX_CALL || st->values[i]->kind == EX_VARARG)) {
                    LcrtRet r = eval_expr_ret(S, F, st->values[i]);
                    for (int k = 0; k < r.n && nv < LCRT_MAXRET; ++k) vals[nv++] = r.v[k];
                } else if (nv < LCRT_MAXRET) {
                    vals[nv++] = eval_expr(S, F, st->values[i]);
                }
            }
            for (int i = 0; i < st->nnames; ++i) add_local(F, st->names[i], i < nv ? vals[i] : lcrt_nil());
            break;
        }
        case ST_ASSIGN: {
            LcrtValue vals[LCRT_MAXRET];
            int nv = 0;
            for (int i = 0; i < st->nvalues; ++i) {
                if (i + 1 == st->nvalues && (st->values[i]->kind == EX_CALL || st->values[i]->kind == EX_VARARG)) {
                    LcrtRet r = eval_expr_ret(S, F, st->values[i]);
                    for (int k = 0; k < r.n && nv < LCRT_MAXRET; ++k) vals[nv++] = r.v[k];
                } else if (nv < LCRT_MAXRET) {
                    vals[nv++] = eval_expr(S, F, st->values[i]);
                }
            }
            for (int i = 0; i < st->ntargets; ++i) assign_target(S, F, st->targets[i], i < nv ? vals[i] : lcrt_nil());
            break;
        }
        case ST_CALL:
            eval_expr_ret(S, F, st->expr);
            break;
        case ST_IF: {
            if (lcrt_truthy(eval_expr(S, F, st->expr))) return exec_block(S, F, st->body, st->nbody);
            for (int i = 0; i < st->nelif; ++i) {
                if (lcrt_truthy(eval_expr(S, F, st->elif_cond[i]))) {
                    return exec_block(S, F, st->elif_body[i], st->elif_n[i]);
                }
            }
            if (st->nelse) return exec_block(S, F, st->else_body, st->nelse);
            break;
        }
        case ST_WHILE:
            while (lcrt_truthy(eval_expr(S, F, st->expr))) {
                Exec b = exec_block(S, F, st->body, st->nbody);
                if (b.returning || b.jumping) return b;
                if (b.breaking) break;
            }
            break;
        case ST_REPEAT:
            for (;;) {
                Exec b = exec_block(S, F, st->body, st->nbody);
                if (b.returning || b.jumping) return b;
                if (b.breaking) break;
                if (lcrt_truthy(eval_expr(S, F, st->expr))) break;
            }
            break;
        case ST_FORNUM: {
            LcrtValue start = eval_expr(S, F, st->expr);
            LcrtValue limit = eval_expr(S, F, st->expr2);
            LcrtValue step = st->expr3 ? eval_expr(S, F, st->expr3) : lcrt_integer(1);
            EvalFrame inner = {0};
            inner.parent = F;
            add_local(&inner, st->name, start);
            LcrtValue i = start;
            while (lcrt_for_continue(i, limit, step)) {
                inner.locals[0].v = i;
                Exec b = exec_block(S, &inner, st->body, st->nbody);
                if (b.returning || b.jumping) {
                    free(inner.locals[0].name);
                    free(inner.locals);
                    return b;
                }
                if (b.breaking) break;
                i = lcrt_add(S, i, step);
            }
            free(inner.locals[0].name);
            free(inner.locals);
            break;
        }
        case ST_FORIN: {
            LcrtValue iter = st->nvalues > 0 ? eval_expr(S, F, st->values[0]) : lcrt_nil();
            LcrtValue state = st->nvalues > 1 ? eval_expr(S, F, st->values[1]) : lcrt_nil();
            LcrtValue ctrl = st->nvalues > 2 ? eval_expr(S, F, st->values[2]) : lcrt_nil();
            for (;;) {
                LcrtValue args[2] = {state, ctrl};
                LcrtRet r = lcrt_call_ret(S, iter, args, 2);
                if (r.n < 1 || r.v[0].type == LCRT_NIL) break;
                ctrl = r.v[0];
                EvalFrame inner = {0};
                inner.parent = F;
                for (int i = 0; i < st->nnames; ++i) add_local(&inner, st->names[i], i < r.n ? r.v[i] : lcrt_nil());
                Exec b = exec_block(S, &inner, st->body, st->nbody);
                for (int i = 0; i < inner.nlocals; ++i) free(inner.locals[i].name);
                free(inner.locals);
                if (b.returning || b.jumping) return b;
                if (b.breaking) break;
            }
            break;
        }
        case ST_FUNC: {
            LcrtValue fn = eval_expr(S, F, st->func);
            if (st->name) add_local(F, st->name, fn);
            else if (st->ntargets) assign_target(S, F, st->targets[0], fn);
            break;
        }
        case ST_RETURN: {
            e.returning = 1;
            e.ret = lcrt_ret0();
            for (int i = 0; i < st->nvalues; ++i) {
                if (i + 1 == st->nvalues && (st->values[i]->kind == EX_CALL || st->values[i]->kind == EX_VARARG)) {
                    LcrtRet r = eval_expr_ret(S, F, st->values[i]);
                    for (int k = 0; k < r.n && e.ret.n < LCRT_MAXRET; ++k) e.ret.v[e.ret.n++] = r.v[k];
                } else if (e.ret.n < LCRT_MAXRET) {
                    e.ret.v[e.ret.n++] = eval_expr(S, F, st->values[i]);
                }
            }
            return e;
        }
        case ST_BREAK:
            e.breaking = 1;
            return e;
        case ST_GOTO:
            e.jumping = st->name;
            return e;
        case ST_LABEL:
            break;
        case ST_DO:
            return exec_block(S, F, st->body, st->nbody);
    }
    return e;
}

static Exec exec_block(LcrtState* S, EvalFrame* parent, EvalStmt** body, int n) {
    EvalFrame F = {0};
    F.parent = parent;
    F.varargs = parent ? parent->varargs : NULL;
    F.nvarargs = parent ? parent->nvarargs : 0;
    Exec e;
    memset(&e, 0, sizeof(e));
    for (int i = 0; i < n; ++i) {
        e = exec_stmt(S, &F, body[i]);
        if (e.jumping) {
            int found = -1;
            for (int j = 0; j < n; ++j) {
                if (body[j]->kind == ST_LABEL && body[j]->name && strcmp(body[j]->name, e.jumping) == 0) {
                    found = j;
                    break;
                }
            }
            if (found >= 0) {
                i = found;
                e.jumping = NULL;
                continue;
            }
            break;
        }
        if (e.returning || e.breaking) break;
    }
    for (int i = 0; i < F.nlocals; ++i) free(F.locals[i].name);
    free(F.locals);
    return e;
}

LcrtRet lcrt_eval_closure(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue box = lcrt_upget(S, 0);
    EvalNode* fn = (EvalNode*)lcrt_userdata_ptr(box);
    if (!fn) lcrt_error(S, "bad interpreted function");
    EvalFrame F = {0};
    int first = 0;
    if (fn->is_method && fn->nparams > 0) {
        add_local(&F, fn->params[0], nargs > 0 ? args[0] : lcrt_nil());
        first = 1;
    }
    for (int i = fn->is_method ? 1 : 0; i < fn->nparams; ++i) {
        int ai = fn->is_method ? i : i;
        add_local(&F, fn->params[i], ai < nargs ? args[ai] : lcrt_nil());
    }
    if (fn->is_vararg) {
        int start = fn->nparams;
        if (fn->is_method) start = fn->nparams; /* params already include self */
        F.nvarargs = nargs > start ? nargs - start : 0;
        F.varargs = F.nvarargs ? args + start : NULL;
    }
    (void)first;
    Exec e = exec_block(S, &F, fn->body, fn->nbody);
    for (int i = 0; i < F.nlocals; ++i) free(F.locals[i].name);
    free(F.locals);
    if (e.jumping) lcrt_error(S, "no visible label for goto");
    return e.returning ? e.ret : lcrt_ret0();
}

LcrtValue lcrt_eval_load(LcrtState* S, const char* source, const char* name) {
    Parser P;
    memset(&P, 0, sizeof(P));
    P.src = source;
    P.p = source;
    P.line = 1;
    P.S = S;
    lcrt_setsource(S, name);
    lex(&P);
    EvalNode* chunk = new_expr(EX_FUNC, 1);
    chunk->is_vararg = 1;
    parse_block(&P, &chunk->body, &chunk->nbody, 0);
    if (P.tok.kind != TK_EOF) lcrt_error(S, "unexpected symbol near end of loaded chunk");
    LcrtValue box = lcrt_newuserdata(S, chunk, 0);
    LcrtUpval* u = lcrt_upval_new(S, box);
    LcrtUpval* ups[1] = {u};
    return lcrt_closure(S, lcrt_eval_closure, 1, ups);
}
