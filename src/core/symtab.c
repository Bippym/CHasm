#include "symtab.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t hash_ptr(const char *p) {
    uint64_t x = (uint64_t)(uintptr_t)p;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static void symtab_grow(SymTab *st) {
    size_t new_cap = st->cap ? st->cap * 2 : 1024;
    Symbol **new_buckets = (Symbol **)calloc(new_cap, sizeof(Symbol *));
    if (!new_buckets) {
        fprintf(stderr, "chasm: fatal: out of memory\n");
        exit(1);
    }

    size_t mask = new_cap - 1;
    for (size_t i = 0; i < st->cap; ++i) {
        Symbol *s = st->buckets[i];
        if (s) {
            size_t idx = (size_t)(hash_ptr(s->name) & mask);
            while (new_buckets[idx]) {
                idx = (idx + 1) & mask;
            }
            new_buckets[idx] = s;
        }
    }

    free(st->buckets);
    st->buckets = new_buckets;
    st->cap = new_cap;
}

void symtab_init(SymTab *st, Arena *arena, StrPool *strpool, size_t initial_cap) {
    st->arena = arena;
    st->strpool = strpool;
    st->count = 0;
    st->head = NULL;
    st->tail = NULL;
    st->current_global = NULL;

    size_t cap = 1024;
    while (cap < initial_cap) cap *= 2;
    st->buckets = (Symbol **)calloc(cap, sizeof(Symbol *));
    if (!st->buckets) {
        fprintf(stderr, "chasm: fatal: out of memory\n");
        exit(1);
    }
    st->cap = cap;
}

void symtab_free(SymTab *st) {
    free(st->buckets);
    st->buckets = NULL;
    st->cap = 0;
    st->count = 0;
    st->head = NULL;
    st->tail = NULL;
}

Symbol *symtab_find(const SymTab *st, const char *name) {
    if (!name || !st->buckets) return NULL;
    const char *interned = strpool_intern(st->strpool, name);
    size_t mask = st->cap - 1;
    size_t idx = (size_t)(hash_ptr(interned) & mask);
    while (st->buckets[idx]) {
        if (st->buckets[idx]->name == interned) {
            return st->buckets[idx];
        }
        idx = (idx + 1) & mask;
    }
    return NULL;
}

Symbol *symtab_get_or_create(SymTab *st, const char *name) {
    if ((st->count + 1) * 10 >= st->cap * 7) {
        symtab_grow(st);
    }
    const char *interned = strpool_intern(st->strpool, name);
    size_t mask = st->cap - 1;
    size_t idx = (size_t)(hash_ptr(interned) & mask);
    while (st->buckets[idx]) {
        if (st->buckets[idx]->name == interned) {
            return st->buckets[idx];
        }
        idx = (idx + 1) & mask;
    }

    Symbol *sym = (Symbol *)arena_calloc(st->arena, 1, sizeof(Symbol));
    sym->name = interned;
    sym->kind = SYM_UNDEF;
    st->buckets[idx] = sym;
    st->count++;

    if (!st->head) {
        st->head = st->tail = sym;
    } else {
        st->tail->next_all = sym;
        st->tail = sym;
    }
    return sym;
}

const char *symtab_resolve_name(SymTab *st, const char *raw_name, bool *is_local_out) {
    size_t len = strlen(raw_name);
    bool is_local = (len > 0 && (raw_name[0] == '.' || raw_name[len - 1] == '$'));
    if (is_local_out) *is_local_out = is_local;

    if (!is_local) {
        return strpool_intern_n(st->strpool, raw_name, len);
    }

    const char *scope = st->current_global ? st->current_global : "__anon";
    size_t scope_len = strlen(scope);
    char stack_buf[256];
    char *buf = stack_buf;
    size_t total = scope_len + 1 + len;
    if (total >= sizeof(stack_buf)) {
        buf = (char *)malloc(total + 1);
        if (!buf) {
            fprintf(stderr, "chasm: fatal: out of memory\n");
            exit(1);
        }
    }
    memcpy(buf, scope, scope_len);
    buf[scope_len] = '@';
    memcpy(buf + scope_len + 1, raw_name, len);
    buf[total] = '\0';

    const char *interned = strpool_intern_n(st->strpool, buf, total);
    if (buf != stack_buf) free(buf);
    return interned;
}
