#include "strpool.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t strpool_hash_n(const char *s, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint8_t)s[i];
        h *= 1099511628211ULL;
    }
    return h ? h : 1;
}

static void strpool_grow(StrPool *sp) {
    size_t new_cap = sp->cap ? sp->cap * 2 : 1024;
    StrPoolEntry *new_entries = (StrPoolEntry *)calloc(new_cap, sizeof(StrPoolEntry));
    if (!new_entries) {
        fprintf(stderr, "chasm: fatal: out of memory\n");
        exit(1);
    }

    size_t mask = new_cap - 1;
    for (size_t i = 0; i < sp->cap; ++i) {
        if (sp->entries[i].str) {
            size_t idx = (size_t)(sp->entries[i].hash & mask);
            while (new_entries[idx].str) {
                idx = (idx + 1) & mask;
            }
            new_entries[idx] = sp->entries[i];
        }
    }

    free(sp->entries);
    sp->entries = new_entries;
    sp->cap = new_cap;
}

void strpool_init(StrPool *sp, Arena *arena, size_t initial_cap) {
    sp->arena = arena;
    sp->entries = NULL;
    sp->cap = 0;
    sp->count = 0;
    size_t cap = 1024;
    while (cap < initial_cap) cap *= 2;
    sp->entries = (StrPoolEntry *)calloc(cap, sizeof(StrPoolEntry));
    if (!sp->entries) {
        fprintf(stderr, "chasm: fatal: out of memory\n");
        exit(1);
    }
    sp->cap = cap;
}

void strpool_free(StrPool *sp) {
    free(sp->entries);
    sp->entries = NULL;
    sp->cap = 0;
    sp->count = 0;
}

const char *strpool_intern_n(StrPool *sp, const char *s, size_t len) {
    if ((sp->count + 1) * 10 >= sp->cap * 7) {
        strpool_grow(sp);
    }

    uint64_t h = strpool_hash_n(s, len);
    size_t mask = sp->cap - 1;
    size_t idx = (size_t)(h & mask);

    while (sp->entries[idx].str) {
        if (sp->entries[idx].hash == h &&
            sp->entries[idx].len == len &&
            memcmp(sp->entries[idx].str, s, len) == 0) {
            return sp->entries[idx].str;
        }
        idx = (idx + 1) & mask;
    }

    char *copy = arena_strndup(sp->arena, s, len);
    sp->entries[idx].str = copy;
    sp->entries[idx].len = (uint32_t)len;
    sp->entries[idx].hash = h;
    sp->count++;
    return copy;
}

const char *strpool_intern(StrPool *sp, const char *s) {
    return strpool_intern_n(sp, s, strlen(s));
}

const char *strpool_intern_lower_n(StrPool *sp, const char *s, size_t len) {
    char stack_buf[256];
    char *buf = stack_buf;
    if (len >= sizeof(stack_buf)) {
        buf = (char *)malloc(len + 1);
        if (!buf) {
            fprintf(stderr, "chasm: fatal: out of memory\n");
            exit(1);
        }
    }
    for (size_t i = 0; i < len; ++i) {
        buf[i] = (char)tolower((unsigned char)s[i]);
    }
    buf[len] = '\0';
    const char *res = strpool_intern_n(sp, buf, len);
    if (buf != stack_buf) free(buf);
    return res;
}

const char *strpool_intern_lower(StrPool *sp, const char *s) {
    return strpool_intern_lower_n(sp, s, strlen(s));
}
