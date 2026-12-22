#include "ir.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void asm_init(Assembly *a) {
    memset(a, 0, sizeof(*a));
    arena_init(&a->arena, 64 * 1024);
    strpool_init(&a->strpool, &a->arena, 2048);
    diag_init(&a->diag);
    symtab_init(&a->symtab, &a->arena, &a->strpool, 2048);
    a->opts.output_format = "bin";
    a->opts.cpu_model = "68000";
    a->opts.big_endian = true;
}

void asm_free(Assembly *a) {
    for (Section *s = a->sections_head; s; s = s->next) {
        free(s->bytes);
        free(s->relocs);
        free(s->lines);
    }
    symtab_free(&a->symtab);
    strpool_free(&a->strpool);
    arena_free(&a->arena);
}

Section *asm_get_or_create_section(Assembly *a, const char *name, SectionType type, SectionMem mem) {
    const char *interned = strpool_intern(&a->strpool, name ? name : "CODE");
    for (Section *s = a->sections_head; s; s = s->next) {
        if (s->name == interned && s->type == type && s->mem == mem) {
            a->current_section = s;
            return s;
        }
    }

    Section *s = (Section *)arena_calloc(&a->arena, 1, sizeof(Section));
    s->name = interned;
    s->type = type;
    s->mem = mem;
    s->index = a->section_count++;

    if (!a->sections_head) {
        a->sections_head = a->sections_tail = s;
    } else {
        a->sections_tail->next = s;
        a->sections_tail = s;
    }
    a->current_section = s;
    return s;
}

Section *asm_ensure_section(Assembly *a) {
    if (a->current_section) {
        return a->current_section;
    }
    return asm_get_or_create_section(a, "CODE", SEC_CODE, MEM_ANY);
}

Atom *asm_add_atom(Assembly *a, Section *sec, AtomKind kind, SourceLoc loc) {
    if (!sec) sec = asm_ensure_section(a);
    Atom *atom = (Atom *)arena_calloc(&a->arena, 1, sizeof(Atom));
    atom->kind = kind;
    atom->loc = loc;
    if (!sec->head) {
        sec->head = sec->tail = atom;
    } else {
        sec->tail->next = atom;
        sec->tail = atom;
    }
    return atom;
}

void section_add_reloc(Section *sec, uint32_t offset, RelocType type, Symbol *sym, int64_t addend) {
    if (sec->reloc_count >= sec->reloc_cap) {
        uint32_t new_cap = sec->reloc_cap ? sec->reloc_cap * 2 : 64;
        Reloc *nr = (Reloc *)realloc(sec->relocs, new_cap * sizeof(Reloc));
        if (!nr) {
            fprintf(stderr, "chasm: fatal: out of memory\n");
            exit(1);
        }
        sec->relocs = nr;
        sec->reloc_cap = new_cap;
    }
    Reloc *r = &sec->relocs[sec->reloc_count++];
    r->offset = offset;
    r->type = type;
    r->sym = sym;
    r->addend = addend;
}

void section_add_line(Section *sec, const char *file, uint32_t line, uint32_t offset) {
    if (sec->line_count >= sec->line_cap) {
        uint32_t new_cap = sec->line_cap ? sec->line_cap * 2 : 128;
        LineEntry *nl = (LineEntry *)realloc(sec->lines, new_cap * sizeof(LineEntry));
        if (!nl) {
            fprintf(stderr, "chasm: fatal: out of memory\n");
            exit(1);
        }
        sec->lines = nl;
        sec->line_cap = new_cap;
    }
    LineEntry *le = &sec->lines[sec->line_count++];
    le->file = file;
    le->line = line;
    le->offset = offset;
}
