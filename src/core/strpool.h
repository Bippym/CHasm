#ifndef CHASM_STRPOOL_H
#define CHASM_STRPOOL_H

#include "arena.h"
#include <stddef.h>
#include <stdint.h>

typedef struct StrPoolEntry {
    const char *str;
    uint32_t len;
    uint64_t hash;
} StrPoolEntry;

typedef struct StrPool {
    Arena *arena;
    StrPoolEntry *entries;
    size_t cap;
    size_t count;
} StrPool;

void strpool_init(StrPool *sp, Arena *arena, size_t initial_cap);
void strpool_free(StrPool *sp);

const char *strpool_intern_n(StrPool *sp, const char *s, size_t len);
const char *strpool_intern(StrPool *sp, const char *s);
const char *strpool_intern_lower_n(StrPool *sp, const char *s, size_t len);
const char *strpool_intern_lower(StrPool *sp, const char *s);

uint64_t strpool_hash_n(const char *s, size_t len);

#endif /* CHASM_STRPOOL_H */
