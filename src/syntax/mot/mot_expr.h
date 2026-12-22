#ifndef CHASM_MOT_EXPR_H
#define CHASM_MOT_EXPR_H

#include "../../core/ir.h"
#include <stdbool.h>

/* Parses a Motorola-syntax expression from *p, advancing *p past the expression.
   Returns NULL on syntax error (reporting via diag_error). */
Expr *mot_parse_expr(Assembly *a, const char **p, SourceLoc loc);

/* Helper: skip horizontal whitespace (spaces/tabs). */
void mot_skip_ws(const char **p);

#endif /* CHASM_MOT_EXPR_H */
