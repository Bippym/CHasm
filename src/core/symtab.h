#ifndef CHASM_SYMTAB_H
#define CHASM_SYMTAB_H

#include "arena.h"
#include "strpool.h"
#include "diag.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct Section Section;
typedef struct Expr Expr;

typedef enum SymKind {
    SYM_UNDEF = 0,
    SYM_LABEL,
    SYM_EQU,
    SYM_SET,
    SYM_EXTERN
} SymKind;

enum SymFlags {
    SYM_FLAG_DEFINED    = 1u << 0,
    SYM_FLAG_EXPORT     = 1u << 1,
    SYM_FLAG_LOCAL      = 1u << 2,
    SYM_FLAG_REFERENCED = 1u << 3
};

typedef struct Symbol {
    const char *name;       /* Interned name */
    SymKind kind;
    uint32_t flags;
    Section *section;       /* For SYM_LABEL */
    int64_t value;          /* Byte offset for SYM_LABEL, constant for SYM_EQU/SYM_SET */
    Expr *expr;             /* Optional deferred expression for SYM_EQU */
    SourceLoc def_loc;
    struct Symbol *next_all;
} Symbol;

typedef struct SymTab {
    Arena *arena;
    StrPool *strpool;
    Symbol **buckets;
    size_t cap;
    size_t count;
    Symbol *head;
    Symbol *tail;
    const char *current_global; /* Scope prefix for local labels (.foo / foo$) */
} SymTab;

void symtab_init(SymTab *st, Arena *arena, StrPool *strpool, size_t initial_cap);
void symtab_free(SymTab *st);

Symbol *symtab_find(const SymTab *st, const char *name);
Symbol *symtab_get_or_create(SymTab *st, const char *name);

/* Resolves a possibly-local label name (leading '.' or trailing '$') into its scoped interned name */
const char *symtab_resolve_name(SymTab *st, const char *raw_name, bool *is_local_out);

#endif /* CHASM_SYMTAB_H */
