#ifndef CHASM_ARENA_H
#define CHASM_ARENA_H

#include <stddef.h>
#include <stdint.h>

typedef struct ArenaBlock ArenaBlock;

typedef struct Arena {
    ArenaBlock *head;
    size_t default_block_size;
    size_t total_allocated;
} Arena;

void arena_init(Arena *a, size_t default_block_size);
void arena_free(Arena *a);

void *arena_alloc(Arena *a, size_t size);
void *arena_alloc_aligned(Arena *a, size_t size, size_t align);
void *arena_calloc(Arena *a, size_t count, size_t size);
char *arena_strdup(Arena *a, const char *s);
char *arena_strndup(Arena *a, const char *s, size_t n);

#endif /* CHASM_ARENA_H */
