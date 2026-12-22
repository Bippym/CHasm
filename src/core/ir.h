#ifndef CHASM_IR_H
#define CHASM_IR_H

#include "arena.h"
#include "strpool.h"
#include "diag.h"
#include "symtab.h"
#include "expr.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct CpuBackend CpuBackend;
typedef struct SyntaxBackend SyntaxBackend;
typedef struct OutputBackend OutputBackend;

typedef enum SectionType {
    SEC_CODE = 0,
    SEC_DATA,
    SEC_BSS
} SectionType;

typedef enum SectionMem {
    MEM_ANY = 0,
    MEM_CHIP,
    MEM_FAST
} SectionMem;

typedef enum RelocType {
    RELOC_ABS32 = 0,
    RELOC_ABS16,
    RELOC_ABS8,
    RELOC_PCREL32,
    RELOC_PCREL16,
    RELOC_PCREL8
} RelocType;

typedef struct Reloc {
    uint32_t offset;
    RelocType type;
    Symbol *sym;
    int64_t addend;
} Reloc;

typedef struct LineEntry {
    const char *file;
    uint32_t line;
    uint32_t offset;
} LineEntry;

typedef enum AtomKind {
    ATOM_LABEL = 0,
    ATOM_INST,
    ATOM_DATA_EXPR,
    ATOM_DATA_BYTES,
    ATOM_SPACE,
    ATOM_ALIGN,
    ATOM_LINE
} AtomKind;

typedef struct Atom {
    AtomKind kind;
    SourceLoc loc;
    uint32_t pc;
    uint32_t size;
    bool locked;        /* Oscillation lock during relaxation */
    struct Atom *next;

    union {
        struct {
            Symbol *sym;
        } label;

        struct {
            void *cpu_data;
        } inst;

        struct {
            Expr **items;
            uint32_t count;
            uint8_t width;      /* 1, 2, or 4 bytes per element */
        } data_expr;

        struct {
            const uint8_t *bytes;
            uint32_t len;
        } data_bytes;

        struct {
            Expr *count_expr;
            Expr *fill_expr;    /* NULL means zero-fill (ds.*) */
            uint8_t width;      /* 1, 2, or 4 bytes per element */
        } space;

        struct {
            uint32_t align;     /* Power-of-two alignment (e.g. 2, 4) */
            uint32_t offset;    /* Optional CNOP offset */
            uint32_t fill;      /* Fill value (usually 0 or NOP 0x4E71) */
        } align;

        struct {
            const char *file;
            uint32_t line;
        } line_info;
    } u;
} Atom;

struct Section {
    const char *name;
    SectionType type;
    SectionMem mem;
    uint32_t index;
    Atom *head;
    Atom *tail;

    /* Filled after layout & emission */
    uint8_t *bytes;
    uint32_t size;
    Reloc *relocs;
    uint32_t reloc_count;
    uint32_t reloc_cap;
    LineEntry *lines;
    uint32_t line_count;
    uint32_t line_cap;

    struct Section *next;
};

#define CHASM_MAX_INCLUDES 32

typedef struct AsmOptions {
    const char *input_file;
    const char *output_file;
    const char *listing_file;   /* -L <file> */
    const char *output_format;  /* "bin", "hunk", "hunkexe" */
    const char *cpu_model;      /* "68000", "68010", "68020" */
    bool line_debug;
    bool no_opt;
    bool big_endian;
    const char *include_dirs[CHASM_MAX_INCLUDES];
    uint32_t include_dir_count;
} AsmOptions;

typedef struct Assembly {
    Arena arena;
    StrPool strpool;
    DiagCtx diag;
    SymTab symtab;
    AsmOptions opts;

    const CpuBackend *cpu;
    const SyntaxBackend *syntax;
    const OutputBackend *output;

    Section *sections_head;
    Section *sections_tail;
    Section *current_section;
    uint32_t section_count;
} Assembly;

void asm_init(Assembly *a);
void asm_free(Assembly *a);

Section *asm_get_or_create_section(Assembly *a, const char *name, SectionType type, SectionMem mem);
Section *asm_ensure_section(Assembly *a);
Atom *asm_add_atom(Assembly *a, Section *sec, AtomKind kind, SourceLoc loc);
void section_add_reloc(Section *sec, uint32_t offset, RelocType type, Symbol *sym, int64_t addend);
void section_add_line(Section *sec, const char *file, uint32_t line, uint32_t offset);

#endif /* CHASM_IR_H */
