#ifndef CHASM_RELAX_H
#define CHASM_RELAX_H

#include "ir.h"
#include <stdbool.h>

/* Runs multi-pass address layout, instruction relaxation, and final byte emission. */
bool asm_layout_and_emit(Assembly *a);

/* Writes a human-readable assembly listing (-L <file>). */
bool asm_write_listing(const Assembly *a, const char *path);

#endif /* CHASM_RELAX_H */
