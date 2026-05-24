#define MODULE_NAME "EXPR"
#include "otsl/expr_parser.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

enum token_type {
    TOK_EOF, TOK_INT, TOK_HEX, TOK_STR, TOK_IDENT,
    TOK_NULL_KW,
    TOK_PLUS, TOK_MINUS, TOK_MUL, TOK_DIV, TOK_MOD,
    TOK_BIT_AND, TOK_BIT_OR, TOK_BIT_XOR, TOK_BIT_NOT,
    TOK_AND, TOK_NOT,
    TOK_EQ, TOK_NE, TOK_LT, TOK_GT, TOK_LE, TOK_GE,
    TOK_SHL, TOK_SHR,
    TOK_QUESTION, TOK_COLON, TOK_COMMA,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACKET, TOK_RBRACKET,
    TOK_LBRACE, TOK_RBRACE, TOK_DOT,
    TOK_ERROR,
};

struct lexer {
    const char *src;
    int         pos;
    enum token_type tok;
    int32_t        ival;
    char           sval[128];
    char           err[128];
};

static int lexer_next(struct lexer *l)
{
    const char *s = l->src + l->pos;

    while (s[0] == ' ' || s[0] == '\t' || s[0] == '\n' || s[0] == '\r') {
        l->pos++;
        s++;
    }

    if (s[0] == '\0') { l->tok = TOK_EOF; return 0; }

    char c = s[0];

    if ((c >= '0' && c <= '9') || (c == '.' && s[1] >= '0' && s[1] <= '9')) {
        if (c == '0' && (s[1] == 'x' || s[1] == 'X')) {
            l->tok = TOK_HEX;
            l->ival = (int32_t)strtol(s + 2, NULL, 16);
            l->pos += 2;
            while (isxdigit((unsigned char)l->src[l->pos])) l->pos++;
        } else {
            l->tok = TOK_INT;
            char *end;
            l->ival = (int32_t)strtol(s, &end, 10);
            l->pos += (int)(end - s);
        }
        return 0;
    }

    if (c == '\'' || c == '"') {
        char quote = c;
        l->pos++;
        int i = 0;
        while (l->src[l->pos] != quote && l->src[l->pos] != '\0' && i < 127) {
            l->sval[i++] = l->src[l->pos++];
        }
        l->sval[i] = '\0';
        if (l->src[l->pos] == quote) l->pos++;
        l->tok = TOK_STR;
        return 0;
    }

    if (isalpha((unsigned char)c) || c == '_') {
        int i = 0;
        while ((isalnum((unsigned char)l->src[l->pos]) || l->src[l->pos] == '_')
               && i < 127) {
            l->sval[i++] = l->src[l->pos++];
        }
        l->sval[i] = '\0';

        if (strcmp(l->sval, "null") == 0)      l->tok = TOK_NULL_KW;
        else                                     l->tok = TOK_IDENT;
        return 0;
    }

    l->pos++;

    switch (c) {
    case '+': l->tok = TOK_PLUS;     break;
    case '-': l->tok = TOK_MINUS;    break;
    case '*': l->tok = TOK_MUL;      break;
    case '/': l->tok = TOK_DIV;      break;
    case '%': l->tok = TOK_MOD;      break;
    case '?': l->tok = TOK_QUESTION; break;
    case ':': l->tok = TOK_COLON;    break;
    case ',': l->tok = TOK_COMMA;    break;
    case '(': l->tok = TOK_LPAREN;   break;
    case ')': l->tok = TOK_RPAREN;   break;
    case '[': l->tok = TOK_LBRACKET; break;
    case ']': l->tok = TOK_RBRACKET; break;
    case '{': l->tok = TOK_LBRACE;   break;
    case '}': l->tok = TOK_RBRACE;   break;
    case '.': l->tok = TOK_DOT;      break;
    case '~': l->tok = TOK_BIT_NOT;  break;

    case '!':
        if (l->src[l->pos] == '=') { l->pos++; l->tok = TOK_NE; }
        else                         l->tok = TOK_NOT;
        break;

    case '=':
        if (l->src[l->pos] == '=') { l->pos++; l->tok = TOK_EQ; }
        else { l->tok = TOK_ERROR; snprintf(l->err, sizeof(l->err), "unexpected '='"); }
        break;

    case '&':
        if (l->src[l->pos] == '&') { l->pos++; l->tok = TOK_AND; }
        else                        l->tok = TOK_BIT_AND;
        break;

    case '|':
        if (l->src[l->pos] == '|') { l->pos++; /* not used */ l->tok = TOK_ERROR; }
        else                        l->tok = TOK_BIT_OR;
        break;

    case '^': l->tok = TOK_BIT_XOR; break;

    case '<':
        if (l->src[l->pos] == '<')      { l->pos++; l->tok = TOK_SHL; }
        else if (l->src[l->pos] == '=') { l->pos++; l->tok = TOK_LE; }
        else                             l->tok = TOK_LT;
        break;

    case '>':
        if (l->src[l->pos] == '>')      { l->pos++; l->tok = TOK_SHR; }
        else if (l->src[l->pos] == '=') { l->pos++; l->tok = TOK_GE; }
        else                             l->tok = TOK_GT;
        break;

    default:
        l->tok = TOK_EOF;
        break;
    }
    return 0;
}

struct bytecode_writer {
    uint8_t *buf;
    int      cap;
    int      len;
};

static void bc_emit(struct bytecode_writer *w, uint8_t byte)
{
    if (w->len < w->cap) w->buf[w->len] = byte;
    w->len++;
}

static void bc_emit32(struct bytecode_writer *w, int32_t val)
{
    bc_emit(w, (uint8_t)(val & 0xFF));
    bc_emit(w, (uint8_t)((val >> 8) & 0xFF));
    bc_emit(w, (uint8_t)((val >> 16) & 0xFF));
    bc_emit(w, (uint8_t)((val >> 24) & 0xFF));
}

static void bc_emit16(struct bytecode_writer *w, int16_t val)
{
    bc_emit(w, (uint8_t)(val & 0xFF));
    bc_emit(w, (uint8_t)((val >> 8) & 0xFF));
}

static void bc_patch16(struct bytecode_writer *w, int pos, int16_t val)
{
    if (pos + 2 <= w->cap) {
        w->buf[pos]     = (uint8_t)(val & 0xFF);
        w->buf[pos + 1] = (uint8_t)((val >> 8) & 0xFF);
    }
}

struct parser {
    struct lexer           lex;
    struct bytecode_writer bc;
    int                    error;
};

static int parse_expr(struct parser *p);

static int token_is_binary(enum token_type t)
{
    return (t >= TOK_PLUS && t <= TOK_GE) || t == TOK_SHL || t == TOK_SHR;
}

static int token_precedence(enum token_type t)
{
    switch (t) {
    case TOK_MUL: case TOK_DIV: case TOK_MOD: return 7;
    case TOK_PLUS: case TOK_MINUS:             return 6;
    case TOK_SHL: case TOK_SHR:                return 5;
    case TOK_LT: case TOK_GT: case TOK_LE:
    case TOK_GE:                               return 4;
    case TOK_EQ: case TOK_NE:                  return 3;
    case TOK_BIT_AND:                          return 2;
    case TOK_BIT_XOR:                          return 1;
    case TOK_BIT_OR:                           return 0;
    default:                                   return -1;
    }
}

static int tok_to_binary_op(enum token_type t)
{
    switch (t) {
    case TOK_PLUS:   return OTSL_OP_ADD;
    case TOK_MINUS:  return OTSL_OP_SUB;
    case TOK_MUL:    return OTSL_OP_MUL;
    case TOK_DIV:    return OTSL_OP_DIV;
    case TOK_MOD:    return OTSL_OP_MOD;
    case TOK_BIT_AND:return OTSL_OP_AND;
    case TOK_BIT_OR: return OTSL_OP_OR;
    case TOK_BIT_XOR:return OTSL_OP_XOR;
    case TOK_SHL:    return OTSL_OP_SHL;
    case TOK_SHR:    return OTSL_OP_SHR;
    case TOK_EQ:     return OTSL_OP_EQ;
    case TOK_NE:     return OTSL_OP_NE;
    case TOK_LT:     return OTSL_OP_LT;
    case TOK_GT:     return OTSL_OP_GT;
    case TOK_LE:     return OTSL_OP_LE;
    case TOK_GE:     return OTSL_OP_GE;
    default:         return -1;
    }
}

static int parse_primary(struct parser *p)
{
    struct lexer *l = &p->lex;

    if (l->tok == TOK_INT) {
        bc_emit(&p->bc, OTSL_OP_PUSH_INT);
        bc_emit32(&p->bc, l->ival);
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_HEX) {
        bc_emit(&p->bc, OTSL_OP_PUSH_INT);
        bc_emit32(&p->bc, l->ival);
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_STR) {
        int slen = (int)strlen(l->sval);
        bc_emit(&p->bc, OTSL_OP_PUSH_STR);
        bc_emit(&p->bc, (uint8_t)slen);
        for (int i = 0; i < slen; i++) bc_emit(&p->bc, (uint8_t)l->sval[i]);
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_NULL_KW) {
        bc_emit(&p->bc, OTSL_OP_PUSH_NULL);
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_IDENT) {
        if (strcmp(l->sval, "value") == 0) {
            bc_emit(&p->bc, OTSL_OP_PUSH_VAR);
            bc_emit(&p->bc, OTSL_VAR_VALUE);
        } else if (strcmp(l->sval, "raw") == 0) {
            bc_emit(&p->bc, OTSL_OP_PUSH_VAR);
            bc_emit(&p->bc, OTSL_VAR_RAW);
        } else if (strcmp(l->sval, "bytes") == 0) {
            bc_emit(&p->bc, OTSL_OP_PUSH_VAR);
            bc_emit(&p->bc, OTSL_VAR_BYTES);
        } else if (strcmp(l->sval, "ep") == 0) {
            bc_emit(&p->bc, OTSL_OP_PUSH_VAR);
            bc_emit(&p->bc, OTSL_VAR_EP);
        } else if (strcmp(l->sval, "prev") == 0) {
            bc_emit(&p->bc, OTSL_OP_PUSH_VAR);
            bc_emit(&p->bc, OTSL_VAR_RAW);
        } else {
            lexer_next(l);
            if (l->tok == TOK_LPAREN) {
                int func_id = -1;
                if (strcmp(l->sval, "round") == 0)     func_id = OTSL_FUNC_ROUND;
                else if (strcmp(l->sval, "low") == 0)  func_id = OTSL_FUNC_LOW;
                else if (strcmp(l->sval, "high") == 0) func_id = OTSL_FUNC_HIGH;
                else if (strcmp(l->sval, "min") == 0)  func_id = OTSL_FUNC_MIN;
                else if (strcmp(l->sval, "max") == 0)  func_id = OTSL_FUNC_MAX;
                else if (strcmp(l->sval, "mireds") == 0) func_id = OTSL_FUNC_MIREDS;
                else if (strcmp(l->sval, "crc8") == 0) func_id = OTSL_FUNC_CRC8;
                else if (strcmp(l->sval, "pow") == 0)  func_id = OTSL_FUNC_POW;
                else if (strcmp(l->sval, "xor") == 0)  func_id = OTSL_FUNC_FXOR;

                if (func_id < 0) {
                    LOG_E("expr_parse unknown function func=%s", l->sval);
                    p->error = 1;
                    return -1;
                }

                lexer_next(l);
                int nargs = 0;
                if (l->tok != TOK_RPAREN) {
                    do {
                        if (l->tok == TOK_COMMA) lexer_next(l);
                        if (parse_expr(p) != 0) return -1;
                        nargs++;
                    } while (l->tok == TOK_COMMA);
                }
                if (l->tok != TOK_RPAREN) {
                    LOG_E("expr_parse expected ')' after args");
                    p->error = 1;
                    return -1;
                }
                lexer_next(l);

                bc_emit(&p->bc, OTSL_OP_CALL);
                bc_emit(&p->bc, (uint8_t)func_id);
                bc_emit(&p->bc, (uint8_t)nargs);
                return 0;
            }
            LOG_E("expr_parse unexpected token after ident='%s' tok=%d",
                  l->sval, l->tok);
            p->error = 1;
            return -1;
        }
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_LPAREN) {
        lexer_next(l);
        if (parse_expr(p) != 0) return -1;
        if (l->tok != TOK_RPAREN) {
            LOG_E("expr_parse expected ')'");
            p->error = 1;
            return -1;
        }
        lexer_next(l);
        return 0;
    }

    if (l->tok == TOK_LBRACKET) {
        lexer_next(l);
        int n = 0;
        if (l->tok != TOK_RBRACKET) {
            do {
                if (l->tok == TOK_COMMA) lexer_next(l);
                if (parse_expr(p) != 0) return -1;
                n++;
            } while (l->tok == TOK_COMMA);
        }
        if (l->tok != TOK_RBRACKET) {
            LOG_E("expr_parse expected ']'");
            p->error = 1;
            return -1;
        }
        lexer_next(l);
        bc_emit(&p->bc, OTSL_OP_PUSH_ARRAY);
        bc_emit(&p->bc, (uint8_t)n);
        return 0;
    }

    if (l->tok == TOK_LBRACE) {
        lexer_next(l);
        if (l->tok == TOK_RBRACE) {
            bc_emit(&p->bc, OTSL_OP_PUSH_OBJECT);
            bc_emit(&p->bc, 0);
            lexer_next(l);
            return 0;
        }
        int npairs = 0;
        do {
            if (l->tok == TOK_COMMA) lexer_next(l);
            if (l->tok != TOK_STR && l->tok != TOK_IDENT) {
                LOG_E("expr_parse expected key string in object");
                p->error = 1;
                return -1;
            }
            int klen = (int)strlen(l->sval);
            bc_emit(&p->bc, OTSL_OP_PUSH_STR);
            bc_emit(&p->bc, (uint8_t)klen);
            for (int i = 0; i < klen; i++) bc_emit(&p->bc, (uint8_t)l->sval[i]);
            lexer_next(l);
            if (l->tok != TOK_COLON) {
                LOG_E("expr_parse expected ':' in object");
                p->error = 1;
                return -1;
            }
            lexer_next(l);
            if (parse_expr(p) != 0) return -1;
            npairs++;
        } while (l->tok == TOK_COMMA);
        if (l->tok != TOK_RBRACE) {
            LOG_E("expr_parse expected '}'");
            p->error = 1;
            return -1;
        }
        lexer_next(l);
        bc_emit(&p->bc, OTSL_OP_PUSH_OBJECT);
        bc_emit(&p->bc, (uint8_t)npairs);
        return 0;
    }

    LOG_E("expr_parse unexpected token tok=%d", l->tok);
    p->error = 1;
    return -1;
}

static int parse_postfix(struct parser *p)
{
    if (parse_primary(p) != 0) return -1;

    struct lexer *l = &p->lex;
    while (1) {
        if (l->tok == TOK_LBRACKET) {
            lexer_next(l);
            if (parse_expr(p) != 0) return -1;
            if (l->tok != TOK_RBRACKET) {
                LOG_E("expr_parse expected ']' after index");
                p->error = 1;
                return -1;
            }
            lexer_next(l);
            bc_emit(&p->bc, OTSL_OP_LOAD_IDX);
            continue;
        }
        if (l->tok == TOK_DOT) {
            lexer_next(l);
            if (l->tok != TOK_IDENT) {
                LOG_E("expr_parse expected field name after '.'");
                p->error = 1;
                return -1;
            }
            int klen = (int)strlen(l->sval);
            bc_emit(&p->bc, OTSL_OP_PUSH_STR);
            bc_emit(&p->bc, (uint8_t)klen);
            for (int i = 0; i < klen; i++) bc_emit(&p->bc, (uint8_t)l->sval[i]);
            lexer_next(l);
            bc_emit(&p->bc, OTSL_OP_LOAD_MEMBER);
            continue;
        }
        break;
    }
    return 0;
}

static int parse_unary(struct parser *p)
{
    struct lexer *l = &p->lex;

    if (l->tok == TOK_MINUS) {
        lexer_next(l);
        if (parse_unary(p) != 0) return -1;
        bc_emit(&p->bc, OTSL_OP_NEG);
        return 0;
    }
    if (l->tok == TOK_NOT || l->tok == TOK_BIT_NOT) {
        lexer_next(l);
        if (parse_unary(p) != 0) return -1;
        bc_emit(&p->bc, OTSL_OP_NOT);
        return 0;
    }
    return parse_postfix(p);
}

static int parse_binary(struct parser *p, int min_prec)
{
    if (parse_unary(p) != 0) return -1;

    struct lexer *l = &p->lex;
    while (token_is_binary(l->tok) && token_precedence(l->tok) >= min_prec) {
        enum token_type op = l->tok;
        int prec = token_precedence(op);
        lexer_next(l);

        if (parse_binary(p, prec + 1) != 0) return -1;

        int bc_op = tok_to_binary_op(op);
        if (bc_op >= 0) bc_emit(&p->bc, (uint8_t)bc_op);
    }

    return 0;
}

static int parse_expr(struct parser *p)
{
    if (parse_binary(p, 0) != 0) return -1;

    struct lexer *l = &p->lex;
    if (l->tok == TOK_QUESTION) {
        lexer_next(l);
        int jmp_false_pos = p->bc.len;
        bc_emit(&p->bc, OTSL_OP_JMP_FALSE);
        bc_emit16(&p->bc, 0);

        if (parse_expr(p) != 0) return -1;

        int jmp_end_pos = p->bc.len;
        bc_emit(&p->bc, OTSL_OP_JMP);
        bc_emit16(&p->bc, 0);

        int then_end = p->bc.len;
        bc_patch16(&p->bc, jmp_false_pos + 1, (int16_t)(then_end - (jmp_false_pos + 3)));

        if (l->tok != TOK_COLON) {
            LOG_E("expr_parse expected ':' in ternary");
            p->error = 1;
            return -1;
        }
        lexer_next(l);

        if (parse_expr(p) != 0) return -1;

        int else_end = p->bc.len;
        bc_patch16(&p->bc, jmp_end_pos + 1, (int16_t)(else_end - (jmp_end_pos + 3)));
    }

    return 0;
}

int expr_parse(const char *source, struct otsl_expr_bytecode *out_bc)
{
    if (!source || !out_bc) return -1;

    struct parser p;
    memset(&p, 0, sizeof(p));
    p.lex.src = source;
    p.lex.pos = 0;
    p.bc.buf  = out_bc->ops;
    p.bc.cap  = OTSL_EXPR_MAX_BYTECODE;
    p.bc.len  = 0;

    lexer_next(&p.lex);

    if (p.lex.tok == TOK_EOF) {
        out_bc->len = 0;
        return 0;
    }

    if (parse_expr(&p) != 0 || p.error) {
        LOG_E("expr_parse failed source='%s'", source);
        out_bc->len = 0;
        return -1;
    }

    if (p.bc.len >= OTSL_EXPR_MAX_BYTECODE) {
        LOG_E("expr_parse bytecode overflow len=%d max=%d",
              p.bc.len, OTSL_EXPR_MAX_BYTECODE);
        out_bc->len = 0;
        return -1;
    }

    out_bc->len = p.bc.len;
    return 0;
}
