#include "arena.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ArenaBlock {
    ArenaBlock *next;
    size_t cap;
    size_t used;
    uint8_t data[];
};

static size_t align_up(size_t val, size_t align) {
    return (val + align - 1) & ~(align - 1);
}

void arena_init(Arena *a, size_t default_block_size) {
    a->head = NULL;
    a->default_block_size = default_block_size ? default_block_size : (64 * 1024);
    a->total_allocated = 0;
}

void arena_free(Arena *a) {
    ArenaBlock *b = a->head;
    while (b) {
        ArenaBlock *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
    a->total_allocated = 0;
}

void *arena_alloc_aligned(Arena *a, size_t size, size_t align) {
    if (align < 1) align = 1;
    if (size == 0) size = 1;

    ArenaBlock *b = a->head;
    size_t aligned_used = b ? align_up(b->used, align) : 0;

    if (!b || aligned_used + size > b->cap) {
        size_t block_cap = a->default_block_size;
        if (size + align > block_cap) {
            block_cap = size + align;
        }
        b = (ArenaBlock *)malloc(sizeof(ArenaBlock) + block_cap);
        if (!b) {
            fprintf(stderr, "chasm: fatal: out of memory\n");
            exit(1);
        }
        b->next = a->head;
        b->cap = block_cap;
        b->used = 0;
        a->head = b;
        aligned_used = 0;
    }

    void *ptr = b->data + aligned_used;
    b->used = aligned_used + size;
    a->total_allocated += size;
    return ptr;
}

void *arena_alloc(Arena *a, size_t size) {
    return arena_alloc_aligned(a, size, sizeof(void *));
}

void *arena_calloc(Arena *a, size_t count, size_t size) {
    size_t total = count * size;
    void *ptr = arena_alloc(a, total);
    memset(ptr, 0, total);
    return ptr;
}

char *arena_strdup(Arena *a, const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s);
    char *copy = (char *)arena_alloc_aligned(a, n + 1, 1);
    memcpy(copy, s, n + 1);
    return copy;
}

char *arena_strndup(Arena *a, const char *s, size_t n) {
    if (!s) return NULL;
    char *copy = (char *)arena_alloc_aligned(a, n + 1, 1);
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}
