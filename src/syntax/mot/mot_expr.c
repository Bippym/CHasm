#include "mot_expr.h"

#include <ctype.h>
#include <string.h>

void mot_skip_ws(const char **p) {
    while (**p == ' ' || **p == '\t') {
        (*p)++;
    }
}

static bool is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_' || c == '.';
}

static bool is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$' || c == '.';
}

static Expr *parse_expr_prec(Assembly *a, const char **p, SourceLoc loc, int min_prec);

static Expr *parse_primary(Assembly *a, const char **p, SourceLoc loc) {
    mot_skip_ws(p);
    const char *s = *p;

    /* Parenthesized expression */
    if (*s == '(') {
        (*p)++;
        Expr *inner = parse_expr_prec(a, p, loc, 0);
        if (!inner) return NULL;
        mot_skip_ws(p);
        if (**p != ')') {
            diag_error(&a->diag, loc, "expected ')' in expression");
            return NULL;
        }
        (*p)++;
        return inner;
    }

    /* Unary operators */
    if (*s == '+') {
        (*p)++;
        Expr *op = parse_primary(a, p, loc);
        return op ? expr_make_unary(&a->arena, OP_POS, op) : NULL;
    }
    if (*s == '-') {
        (*p)++;
        Expr *op = parse_primary(a, p, loc);
        return op ? expr_make_unary(&a->arena, OP_NEG, op) : NULL;
    }
    if (*s == '~') {
        (*p)++;
        Expr *op = parse_primary(a, p, loc);
        return op ? expr_make_unary(&a->arena, OP_BITNOT, op) : NULL;
    }
    if (*s == '!') {
        (*p)++;
        Expr *op = parse_primary(a, p, loc);
        return op ? expr_make_unary(&a->arena, OP_LOGNOT, op) : NULL;
    }

    /* Current PC '*' */
    if (*s == '*') {
        (*p)++;
        return expr_make_pc(&a->arena);
    }

    /* Hex literal $xxxx */
    if (*s == '$') {
        (*p)++;
        const char *start = *p;
        uint64_t val = 0;
        while (isxdigit((unsigned char)**p)) {
            char c = **p;
            uint64_t d = (c >= '0' && c <= '9') ? (uint64_t)(c - '0')
                       : (c >= 'a' && c <= 'f') ? (uint64_t)(c - 'a' + 10)
                       : (uint64_t)(c - 'A' + 10);
            val = (val << 4) | d;
            (*p)++;
        }
        if (*p == start) {
            diag_error(&a->diag, loc, "expected hex digits after '$'");
            return NULL;
        }
        return expr_make_int(&a->arena, (int64_t)val);
    }

    /* Binary literal %0101 */
    if (*s == '%') {
        (*p)++;
        const char *start = *p;
        uint64_t val = 0;
        while (**p == '0' || **p == '1') {
            val = (val << 1) | (uint64_t)(**p - '0');
            (*p)++;
        }
        if (*p == start) {
            diag_error(&a->diag, loc, "expected binary digits after '%%'");
            return NULL;
        }
        return expr_make_int(&a->arena, (int64_t)val);
    }

    /* Octal literal @777 */
    if (*s == '@') {
        (*p)++;
        const char *start = *p;
        uint64_t val = 0;
        while (**p >= '0' && **p <= '7') {
            val = (val << 3) | (uint64_t)(**p - '0');
            (*p)++;
        }
        if (*p == start) {
            diag_error(&a->diag, loc, "expected octal digits after '@'");
            return NULL;
        }
        return expr_make_int(&a->arena, (int64_t)val);
    }

    /* Character / multi-char literal 'A' or 'ABCD' */
    if (*s == '\'' || *s == '"') {
        char quote = *s;
        (*p)++;
        uint64_t val = 0;
        int count = 0;
        while (**p && **p != quote) {
            uint8_t ch = (uint8_t)**p;
            (*p)++;
            val = (val << 8) | ch;
            count++;
        }
        if (**p != quote) {
            diag_error(&a->diag, loc, "unterminated character constant");
            return NULL;
        }
        (*p)++;
        if (count == 0 || count > 8) {
            diag_error(&a->diag, loc, "invalid character constant length (%d)", count);
            return NULL;
        }
        return expr_make_int(&a->arena, (int64_t)val);
    }

    /* Decimal or 0x hex literal */
    if (isdigit((unsigned char)*s)) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            (*p) += 2;
            uint64_t val = 0;
            while (isxdigit((unsigned char)**p)) {
                char c = **p;
                uint64_t d = (c >= '0' && c <= '9') ? (uint64_t)(c - '0')
                           : (c >= 'a' && c <= 'f') ? (uint64_t)(c - 'a' + 10)
                           : (uint64_t)(c - 'A' + 10);
                val = (val << 4) | d;
                (*p)++;
            }
            return expr_make_int(&a->arena, (int64_t)val);
        }
        uint64_t val = 0;
        while (isdigit((unsigned char)**p)) {
            val = val * 10 + (uint64_t)(**p - '0');
            (*p)++;
        }
        return expr_make_int(&a->arena, (int64_t)val);
    }

    /* Symbol identifier */
    if (is_ident_start(*s)) {
        const char *start = s;
        (*p)++;
        while (is_ident_char(**p)) {
            /* Stop before .w / .l size suffix on address expressions */
            if (**p == '.' &&
                ((*p)[1] == 'w' || (*p)[1] == 'W' || (*p)[1] == 'l' || (*p)[1] == 'L' ||
                 (*p)[1] == 'b' || (*p)[1] == 'B' || (*p)[1] == 's' || (*p)[1] == 'S') &&
                !is_ident_char((*p)[2])) {
                break;
            }
            (*p)++;
        }
        size_t len = (size_t)(*p - start);
        char name_buf[256];
        if (len >= sizeof(name_buf)) len = sizeof(name_buf) - 1;
        memcpy(name_buf, start, len);
        name_buf[len] = '\0';

        bool is_local = false;
        const char *resolved = symtab_resolve_name(&a->symtab, name_buf, &is_local);
        Symbol *sym = symtab_get_or_create(&a->symtab, resolved);
        sym->flags |= SYM_FLAG_REFERENCED;
        if (is_local) sym->flags |= SYM_FLAG_LOCAL;
        if (sym->kind == SYM_SET && (sym->flags & SYM_FLAG_DEFINED)) {
            return expr_make_int(&a->arena, sym->value);
        }
        return expr_make_sym(&a->arena, sym);
    }

    diag_error(&a->diag, loc, "unexpected character '%c' in expression", *s ? *s : '?');
    return NULL;
}

static bool peek_binop(const char *s, ExprOp *op_out, int *prec_out, int *len_out) {
    if (s[0] == '<' && s[1] == '<') { *op_out = OP_SHL; *prec_out = 7; *len_out = 2; return true; }
    if (s[0] == '>' && s[1] == '>') { *op_out = OP_SHR; *prec_out = 7; *len_out = 2; return true; }
    if (s[0] == '=' && s[1] == '=') { *op_out = OP_EQ;  *prec_out = 4; *len_out = 2; return true; }
    if (s[0] == '!' && s[1] == '=') { *op_out = OP_NE;  *prec_out = 4; *len_out = 2; return true; }
    if (s[0] == '<' && s[1] == '>') { *op_out = OP_NE;  *prec_out = 4; *len_out = 2; return true; }
    if (s[0] == '<' && s[1] == '=') { *op_out = OP_LE;  *prec_out = 5; *len_out = 2; return true; }
    if (s[0] == '>' && s[1] == '=') { *op_out = OP_GE;  *prec_out = 5; *len_out = 2; return true; }
    if (s[0] == '&' && s[1] == '&') { *op_out = OP_LOGAND; *prec_out = 2; *len_out = 2; return true; }
    if (s[0] == '|' && s[1] == '|') { *op_out = OP_LOGOR;  *prec_out = 1; *len_out = 2; return true; }

    switch (s[0]) {
    case '*': *op_out = OP_MUL;    *prec_out = 9; *len_out = 1; return true;
    case '/': *op_out = OP_DIV;    *prec_out = 9; *len_out = 1; return true;
    case '%': *op_out = OP_MOD;    *prec_out = 9; *len_out = 1; return true;
    case '+': *op_out = OP_ADD;    *prec_out = 8; *len_out = 1; return true;
    case '-': *op_out = OP_SUB;    *prec_out = 8; *len_out = 1; return true;
    case '&': *op_out = OP_BITAND; *prec_out = 6; *len_out = 1; return true;
    case '^': *op_out = OP_BITXOR; *prec_out = 5; *len_out = 1; return true;
    case '|': *op_out = OP_BITOR;  *prec_out = 3; *len_out = 1; return true;
    case '!': *op_out = OP_BITOR;  *prec_out = 3; *len_out = 1; return true; /* Motorola '!' = bitwise OR */
    case '<': *op_out = OP_LT;     *prec_out = 5; *len_out = 1; return true;
    case '>': *op_out = OP_GT;     *prec_out = 5; *len_out = 1; return true;
    case '=': *op_out = OP_EQ;     *prec_out = 4; *len_out = 1; return true;
    default:  return false;
    }
}

static Expr *parse_expr_prec(Assembly *a, const char **p, SourceLoc loc, int min_prec) {
    Expr *lhs = parse_primary(a, p, loc);
    if (!lhs) return NULL;

    for (;;) {
        mot_skip_ws(p);
        ExprOp op;
        int prec, len;
        if (!peek_binop(*p, &op, &prec, &len) || prec < min_prec) {
            break;
        }
        (*p) += len;
        Expr *rhs = parse_expr_prec(a, p, loc, prec + 1);
        if (!rhs) return NULL;
        lhs = expr_make_binary(&a->arena, op, lhs, rhs);
    }

    return lhs;
}

Expr *mot_parse_expr(Assembly *a, const char **p, SourceLoc loc) {
    return parse_expr_prec(a, p, loc, 0);
}
