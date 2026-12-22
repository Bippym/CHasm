#include "expr.h"

Expr *expr_make_int(Arena *a, int64_t val) {
    Expr *e = (Expr *)arena_calloc(a, 1, sizeof(Expr));
    e->kind = EXPR_INT;
    e->int_val = val;
    return e;
}

Expr *expr_make_sym(Arena *a, Symbol *sym) {
    Expr *e = (Expr *)arena_calloc(a, 1, sizeof(Expr));
    e->kind = EXPR_SYM;
    e->sym = sym;
    return e;
}

Expr *expr_make_pc(Arena *a) {
    Expr *e = (Expr *)arena_calloc(a, 1, sizeof(Expr));
    e->kind = EXPR_PC;
    return e;
}

Expr *expr_make_unary(Arena *a, ExprOp op, Expr *operand) {
    Expr *e = (Expr *)arena_calloc(a, 1, sizeof(Expr));
    e->kind = EXPR_UNARY;
    e->op = op;
    e->lhs = operand;
    return e;
}

Expr *expr_make_binary(Arena *a, ExprOp op, Expr *lhs, Expr *rhs) {
    Expr *e = (Expr *)arena_calloc(a, 1, sizeof(Expr));
    e->kind = EXPR_BINARY;
    e->op = op;
    e->lhs = lhs;
    e->rhs = rhs;
    return e;
}

static bool eval_internal(const Expr *e, const Section *cur_sec, uint32_t cur_pc, ExprVal *out, int depth) {
    if (!e || depth > 64) {
        out->kind = VAL_UNDEF;
        return false;
    }

    switch (e->kind) {
    case EXPR_INT:
        out->kind = VAL_CONST;
        out->val = e->int_val;
        out->sym = NULL;
        out->sec = NULL;
        return true;

    case EXPR_PC:
        out->kind = VAL_PC_REL;
        out->val = (int64_t)cur_pc;
        out->sym = NULL;
        out->sec = cur_sec;
        return true;

    case EXPR_SYM: {
        Symbol *s = e->sym;
        if (!s) {
            out->kind = VAL_UNDEF;
            return false;
        }
        if (s->kind == SYM_EQU || s->kind == SYM_SET) {
            if (s->expr) {
                return eval_internal(s->expr, cur_sec, cur_pc, out, depth + 1);
            }
            if (s->flags & SYM_FLAG_DEFINED) {
                out->kind = VAL_CONST;
                out->val = s->value;
                out->sym = NULL;
                out->sec = NULL;
                return true;
            }
            out->kind = VAL_UNDEF;
            return false;
        }
        if (s->kind == SYM_LABEL && (s->flags & SYM_FLAG_DEFINED)) {
            out->kind = VAL_RELOC;
            out->val = 0;
            out->sym = s;
            out->sec = s->section;
            return true;
        }
        if (s->kind == SYM_EXTERN) {
            out->kind = VAL_RELOC;
            out->val = 0;
            out->sym = s;
            out->sec = NULL;
            return true;
        }
        out->kind = VAL_UNDEF;
        return false;
    }

    case EXPR_UNARY: {
        ExprVal v;
        if (!eval_internal(e->lhs, cur_sec, cur_pc, &v, depth + 1)) {
            out->kind = VAL_UNDEF;
            return false;
        }
        if (v.kind != VAL_CONST) {
            if (e->op == OP_POS) {
                *out = v;
                return true;
            }
            out->kind = VAL_UNDEF;
            return false;
        }
        out->kind = VAL_CONST;
        out->sym = NULL;
        out->sec = NULL;
        switch (e->op) {
        case OP_POS:    out->val = v.val; break;
        case OP_NEG:    out->val = -v.val; break;
        case OP_BITNOT: out->val = ~v.val; break;
        case OP_LOGNOT: out->val = !v.val; break;
        default:        out->kind = VAL_UNDEF; return false;
        }
        return true;
    }

    case EXPR_BINARY: {
        ExprVal lv, rv;
        if (!eval_internal(e->lhs, cur_sec, cur_pc, &lv, depth + 1) ||
            !eval_internal(e->rhs, cur_sec, cur_pc, &rv, depth + 1)) {
            out->kind = VAL_UNDEF;
            return false;
        }

        /* Relocatable + Const or Const + Relocatable */
        if (e->op == OP_ADD) {
            if (lv.kind == VAL_CONST && rv.kind == VAL_CONST) {
                out->kind = VAL_CONST;
                out->val = lv.val + rv.val;
                out->sym = NULL;
                out->sec = NULL;
                return true;
            }
            if ((lv.kind == VAL_RELOC || lv.kind == VAL_PC_REL) && rv.kind == VAL_CONST) {
                *out = lv;
                out->val += rv.val;
                return true;
            }
            if (lv.kind == VAL_CONST && (rv.kind == VAL_RELOC || rv.kind == VAL_PC_REL)) {
                *out = rv;
                out->val += lv.val;
                return true;
            }
            out->kind = VAL_UNDEF;
            return false;
        }

        /* Relocatable - Const, or LabelA - LabelB in same section */
        if (e->op == OP_SUB) {
            if (lv.kind == VAL_CONST && rv.kind == VAL_CONST) {
                out->kind = VAL_CONST;
                out->val = lv.val - rv.val;
                out->sym = NULL;
                out->sec = NULL;
                return true;
            }
            if ((lv.kind == VAL_RELOC || lv.kind == VAL_PC_REL) && rv.kind == VAL_CONST) {
                *out = lv;
                out->val -= rv.val;
                return true;
            }
            if ((lv.kind == VAL_RELOC || lv.kind == VAL_PC_REL) &&
                (rv.kind == VAL_RELOC || rv.kind == VAL_PC_REL) &&
                lv.sec != NULL && lv.sec == rv.sec) {
                int64_t l_off = (lv.kind == VAL_RELOC ? lv.sym->value : 0) + lv.val;
                int64_t r_off = (rv.kind == VAL_RELOC ? rv.sym->value : 0) + rv.val;
                out->kind = VAL_CONST;
                out->val = l_off - r_off;
                out->sym = NULL;
                out->sec = NULL;
                return true;
            }
            out->kind = VAL_UNDEF;
            return false;
        }

        /* All other binary operators require both sides to be constants */
        if (lv.kind != VAL_CONST || rv.kind != VAL_CONST) {
            out->kind = VAL_UNDEF;
            return false;
        }

        out->kind = VAL_CONST;
        out->sym = NULL;
        out->sec = NULL;
        switch (e->op) {
        case OP_MUL:    out->val = lv.val * rv.val; break;
        case OP_DIV:
            if (rv.val == 0) { out->kind = VAL_UNDEF; return false; }
            out->val = lv.val / rv.val;
            break;
        case OP_MOD:
            if (rv.val == 0) { out->kind = VAL_UNDEF; return false; }
            out->val = lv.val % rv.val;
            break;
        case OP_SHL:    out->val = (int64_t)((uint64_t)lv.val << (rv.val & 63)); break;
        case OP_SHR:    out->val = lv.val >> (rv.val & 63); break;
        case OP_BITAND: out->val = lv.val & rv.val; break;
        case OP_BITOR:  out->val = lv.val | rv.val; break;
        case OP_BITXOR: out->val = lv.val ^ rv.val; break;
        case OP_EQ:     out->val = (lv.val == rv.val) ? 1 : 0; break;
        case OP_NE:     out->val = (lv.val != rv.val) ? 1 : 0; break;
        case OP_LT:     out->val = (lv.val <  rv.val) ? 1 : 0; break;
        case OP_LE:     out->val = (lv.val <= rv.val) ? 1 : 0; break;
        case OP_GT:     out->val = (lv.val >  rv.val) ? 1 : 0; break;
        case OP_GE:     out->val = (lv.val >= rv.val) ? 1 : 0; break;
        case OP_LOGAND: out->val = (lv.val && rv.val) ? 1 : 0; break;
        case OP_LOGOR:  out->val = (lv.val || rv.val) ? 1 : 0; break;
        default:        out->kind = VAL_UNDEF; return false;
        }
        return true;
    }
    }

    out->kind = VAL_UNDEF;
    return false;
}

bool expr_eval(const Expr *e, const Section *cur_sec, uint32_t cur_pc, ExprVal *out) {
    return eval_internal(e, cur_sec, cur_pc, out, 0);
}
