#ifndef CHASM_EXPR_H
#define CHASM_EXPR_H

#include "arena.h"
#include "symtab.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum ExprKind {
    EXPR_INT = 0,
    EXPR_SYM,
    EXPR_PC,        /* Current location counter '*' */
    EXPR_UNARY,
    EXPR_BINARY
} ExprKind;

typedef enum ExprOp {
    OP_NONE = 0,
    /* Unary */
    OP_POS,
    OP_NEG,
    OP_BITNOT,
    OP_LOGNOT,
    /* Binary */
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_MOD,
    OP_SHL,
    OP_SHR,
    OP_BITAND,
    OP_BITOR,
    OP_BITXOR,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_LE,
    OP_GT,
    OP_GE,
    OP_LOGAND,
    OP_LOGOR
} ExprOp;

struct Expr {
    ExprKind kind;
    ExprOp op;
    int64_t int_val;
    Symbol *sym;
    Expr *lhs;
    Expr *rhs;
};

typedef enum ExprValKind {
    VAL_UNDEF = 0,  /* Contains undefined symbol(s) or invalid reloc op */
    VAL_CONST,      /* Pure integer constant: val */
    VAL_RELOC,      /* sym + val (where sym is a label or extern) */
    VAL_PC_REL      /* cur_sec + val (from '*') */
} ExprValKind;

typedef struct ExprVal {
    ExprValKind kind;
    int64_t val;
    Symbol *sym;
    const Section *sec; /* Section of sym (if defined label) or cur_sec (if VAL_PC_REL) */
} ExprVal;

Expr *expr_make_int(Arena *a, int64_t val);
Expr *expr_make_sym(Arena *a, Symbol *sym);
Expr *expr_make_pc(Arena *a);
Expr *expr_make_unary(Arena *a, ExprOp op, Expr *operand);
Expr *expr_make_binary(Arena *a, ExprOp op, Expr *lhs, Expr *rhs);

bool expr_eval(const Expr *e, const Section *cur_sec, uint32_t cur_pc, ExprVal *out);

#endif /* CHASM_EXPR_H */
