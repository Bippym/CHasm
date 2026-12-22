#include "../output.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HUNK_UNIT      0x03E7u
#define HUNK_NAME      0x03E8u
#define HUNK_CODE      0x03E9u
#define HUNK_DATA      0x03EAu
#define HUNK_BSS       0x03EBu
#define HUNK_RELOC32   0x03ECu
#define HUNK_EXT       0x03EFu
#define HUNK_SYMBOL    0x03F0u
#define HUNK_DEBUG     0x03F1u
#define HUNK_END       0x03F2u
#define HUNK_HEADER    0x03F3u

#define HUNKF_CHIP     (1u << 30)
#define HUNKF_FAST     (1u << 31)

#define EXT_DEF        1u
#define EXT_ABS        2u
#define EXT_REF32      129u
#define EXT_REF16      131u
#define EXT_REF8       132u
#define EXT_RELREF32   136u
#define EXT_ABSREF16   138u
#define EXT_ABSREF8    139u

static void put_u32(FILE *f, uint32_t v) {
    uint8_t b[4];
    b[0] = (uint8_t)((v >> 24) & 0xFF);
    b[1] = (uint8_t)((v >> 16) & 0xFF);
    b[2] = (uint8_t)((v >> 8) & 0xFF);
    b[3] = (uint8_t)(v & 0xFF);
    fwrite(b, 1, 4, f);
}

static uint32_t str_longs(const char *s) {
    size_t len = s ? strlen(s) : 0;
    return (uint32_t)((len + 3) / 4);
}

static void put_hunk_str(FILE *f, const char *s) {
    size_t len = s ? strlen(s) : 0;
    uint32_t longs = (uint32_t)((len + 3) / 4);
    put_u32(f, longs);
    if (longs > 0) {
        fwrite(s, 1, len, f);
        size_t pad = (size_t)longs * 4 - len;
        uint8_t zeros[4] = {0, 0, 0, 0};
        if (pad > 0) fwrite(zeros, 1, pad, f);
    }
}

static void put_ext_header(FILE *f, uint8_t ext_type, const char *name) {
    size_t len = name ? strlen(name) : 0;
    uint32_t longs = (uint32_t)((len + 3) / 4);
    put_u32(f, ((uint32_t)ext_type << 24) | (longs & 0x00FFFFFFu));
    if (longs > 0) {
        fwrite(name, 1, len, f);
        size_t pad = (size_t)longs * 4 - len;
        uint8_t zeros[4] = {0, 0, 0, 0};
        if (pad > 0) fwrite(zeros, 1, pad, f);
    }
}

static uint32_t mem_flag_bits(SectionMem mem) {
    if (mem == MEM_CHIP) return HUNKF_CHIP;
    if (mem == MEM_FAST) return HUNKF_FAST;
    return 0;
}

static uint32_t sec_hunk_id(SectionType type) {
    if (type == SEC_CODE) return HUNK_CODE;
    if (type == SEC_DATA) return HUNK_DATA;
    return HUNK_BSS;
}

static void emit_reloc32(FILE *f, const Assembly *a, const Section *sec) {
    /* Count internal ABS32 relocations grouped by target section index */
    bool any = false;
    for (uint32_t i = 0; i < sec->reloc_count; ++i) {
        const Reloc *r = &sec->relocs[i];
        if (r->type == RELOC_ABS32 && r->sym && r->sym->kind == SYM_LABEL && r->sym->section) {
            any = true;
            break;
        }
    }
    if (!any) return;

    put_u32(f, HUNK_RELOC32);
    for (uint32_t target_idx = 0; target_idx < a->section_count; ++target_idx) {
        uint32_t cnt = 0;
        for (uint32_t i = 0; i < sec->reloc_count; ++i) {
            const Reloc *r = &sec->relocs[i];
            if (r->type == RELOC_ABS32 && r->sym && r->sym->kind == SYM_LABEL &&
                r->sym->section && r->sym->section->index == target_idx) {
                cnt++;
            }
        }
        if (cnt == 0) continue;
        put_u32(f, cnt);
        put_u32(f, target_idx);
        for (uint32_t i = 0; i < sec->reloc_count; ++i) {
            const Reloc *r = &sec->relocs[i];
            if (r->type == RELOC_ABS32 && r->sym && r->sym->kind == SYM_LABEL &&
                r->sym->section && r->sym->section->index == target_idx) {
                put_u32(f, r->offset);
            }
        }
    }
    put_u32(f, 0); /* terminator */
}

static uint8_t reloc_to_ext_ref(RelocType rt) {
    switch (rt) {
    case RELOC_ABS32:   return EXT_REF32;
    case RELOC_PCREL16: return EXT_REF16;
    case RELOC_PCREL8:  return EXT_REF8;
    case RELOC_PCREL32: return EXT_RELREF32;
    case RELOC_ABS16:   return EXT_ABSREF16;
    case RELOC_ABS8:    return EXT_ABSREF8;
    default:            return EXT_REF32;
    }
}

typedef struct ExtRefGroup {
    Symbol *sym;
    uint8_t ext_type;
    uint32_t *offsets;
    uint32_t count;
    uint32_t cap;
} ExtRefGroup;

static void emit_ext(FILE *f, const Assembly *a, const Section *sec, bool is_first_sec) {
    /* Collect external references in this section */
    ExtRefGroup *groups = NULL;
    uint32_t group_count = 0, group_cap = 0;

    for (uint32_t i = 0; i < sec->reloc_count; ++i) {
        const Reloc *r = &sec->relocs[i];
        if (!r->sym || r->sym->kind != SYM_EXTERN) continue;
        uint8_t et = reloc_to_ext_ref(r->type);

        ExtRefGroup *g = NULL;
        for (uint32_t j = 0; j < group_count; ++j) {
            if (groups[j].sym == r->sym && groups[j].ext_type == et) {
                g = &groups[j];
                break;
            }
        }
        if (!g) {
            if (group_count >= group_cap) {
                group_cap = group_cap ? group_cap * 2 : 16;
                groups = (ExtRefGroup *)realloc(groups, group_cap * sizeof(ExtRefGroup));
            }
            g = &groups[group_count++];
            memset(g, 0, sizeof(*g));
            g->sym = r->sym;
            g->ext_type = et;
        }
        if (g->count >= g->cap) {
            g->cap = g->cap ? g->cap * 2 : 8;
            g->offsets = (uint32_t *)realloc(g->offsets, g->cap * sizeof(uint32_t));
        }
        g->offsets[g->count++] = r->offset;
    }

    /* Check if any exported definitions belong to this section */
    bool any_defs = false;
    for (Symbol *s = a->symtab.head; s; s = s->next_all) {
        if (!(s->flags & SYM_FLAG_EXPORT) || !(s->flags & SYM_FLAG_DEFINED)) continue;
        if (s->kind == SYM_LABEL && s->section == sec) { any_defs = true; break; }
        if (is_first_sec && (s->kind == SYM_EQU || s->kind == SYM_SET)) { any_defs = true; break; }
    }

    if (!any_defs && group_count == 0) {
        free(groups);
        return;
    }

    put_u32(f, HUNK_EXT);

    /* Exported definitions */
    for (Symbol *s = a->symtab.head; s; s = s->next_all) {
        if (!(s->flags & SYM_FLAG_EXPORT) || !(s->flags & SYM_FLAG_DEFINED)) continue;
        if (s->kind == SYM_LABEL && s->section == sec) {
            put_ext_header(f, EXT_DEF, s->name);
            put_u32(f, (uint32_t)s->value);
        } else if (is_first_sec && (s->kind == SYM_EQU || s->kind == SYM_SET)) {
            put_ext_header(f, EXT_ABS, s->name);
            put_u32(f, (uint32_t)s->value);
        }
    }

    /* External references */
    for (uint32_t j = 0; j < group_count; ++j) {
        put_ext_header(f, groups[j].ext_type, groups[j].sym->name);
        put_u32(f, groups[j].count);
        for (uint32_t k = 0; k < groups[j].count; ++k) {
            put_u32(f, groups[j].offsets[k]);
        }
        free(groups[j].offsets);
    }
    free(groups);

    put_u32(f, 0); /* terminator */
}

static void emit_symbols(FILE *f, const Assembly *a, const Section *sec) {
    bool any = false;
    for (Symbol *s = a->symtab.head; s; s = s->next_all) {
        if (s->kind == SYM_LABEL && (s->flags & SYM_FLAG_DEFINED) &&
            !(s->flags & SYM_FLAG_LOCAL) && s->section == sec) {
            any = true;
            break;
        }
    }
    if (!any) return;

    put_u32(f, HUNK_SYMBOL);
    for (Symbol *s = a->symtab.head; s; s = s->next_all) {
        if (s->kind == SYM_LABEL && (s->flags & SYM_FLAG_DEFINED) &&
            !(s->flags & SYM_FLAG_LOCAL) && s->section == sec) {
            put_hunk_str(f, s->name);
            put_u32(f, (uint32_t)s->value);
        }
    }
    put_u32(f, 0);
}

static void emit_line_debug(FILE *f, const Section *sec) {
    if (sec->line_count == 0) return;

    uint32_t i = 0;
    while (i < sec->line_count) {
        const char *fname = sec->lines[i].file ? sec->lines[i].file : "";
        uint32_t start = i;
        while (i < sec->line_count && sec->lines[i].file == sec->lines[start].file) {
            i++;
        }
        uint32_t count = i - start;
        uint32_t flongs = str_longs(fname);
        uint32_t payload_longs = 3 + flongs + count * 2;

        put_u32(f, HUNK_DEBUG);
        put_u32(f, payload_longs);
        put_u32(f, 0);           /* base offset */
        put_u32(f, 0x4C494E45u); /* "LINE" */
        put_hunk_str(f, fname);
        for (uint32_t k = start; k < i; ++k) {
            put_u32(f, sec->lines[k].line);
            put_u32(f, sec->lines[k].offset);
        }
    }
}

static const char *basename_of(const char *path) {
    if (!path) return "unit";
    const char *s1 = strrchr(path, '/');
    const char *s2 = strrchr(path, '\\');
    const char *s = (s1 > s2) ? s1 : s2;
    return s ? s + 1 : path;
}

static bool write_hunk_obj(Assembly *a, const char *output_path) {
    FILE *f = fopen(output_path, "wb");
    if (!f) {
        SourceLoc loc = { output_path, 0, 0 };
        diag_error(&a->diag, loc, "cannot open output file '%s'", output_path);
        return false;
    }

    /* HUNK_UNIT */
    put_u32(f, HUNK_UNIT);
    put_hunk_str(f, basename_of(a->opts.input_file));

    bool is_first = true;
    for (Section *sec = a->sections_head; sec; sec = sec->next) {
        /* HUNK_NAME */
        put_u32(f, HUNK_NAME);
        put_hunk_str(f, sec->name ? sec->name : "CODE");

        /* HUNK_CODE / HUNK_DATA / HUNK_BSS */
        uint32_t size_longs = (sec->size + 3) / 4;
        put_u32(f, sec_hunk_id(sec->type) | mem_flag_bits(sec->mem));
        put_u32(f, size_longs);
        if (sec->type != SEC_BSS && size_longs > 0) {
            if (sec->bytes && sec->size > 0) {
                fwrite(sec->bytes, 1, sec->size, f);
            }
            uint32_t pad = size_longs * 4 - sec->size;
            if (pad == 2 && sec->type == SEC_CODE) {
                uint8_t nop[2] = {0x4E, 0x71};
                fwrite(nop, 1, 2, f);
            } else if (pad > 0) {
                uint8_t zeros[4] = {0, 0, 0, 0};
                fwrite(zeros, 1, pad, f);
            }
        }

        /* Relocations, externals, symbols, line debug */
        emit_reloc32(f, a, sec);
        emit_ext(f, a, sec, is_first);
        emit_symbols(f, a, sec);
        if (a->opts.line_debug) {
            emit_line_debug(f, sec);
        }

        put_u32(f, HUNK_END);
        is_first = false;
    }

    fclose(f);
    return true;
}

static bool write_hunk_exe(Assembly *a, const char *output_path) {
    FILE *f = fopen(output_path, "wb");
    if (!f) {
        SourceLoc loc = { output_path, 0, 0 };
        diag_error(&a->diag, loc, "cannot open output file '%s'", output_path);
        return false;
    }

    /* HUNK_HEADER */
    put_u32(f, HUNK_HEADER);
    put_u32(f, 0); /* no resident library names */
    put_u32(f, a->section_count);
    put_u32(f, 0);
    put_u32(f, a->section_count > 0 ? a->section_count - 1 : 0);

    for (Section *sec = a->sections_head; sec; sec = sec->next) {
        uint32_t size_longs = (sec->size + 3) / 4;
        put_u32(f, size_longs | mem_flag_bits(sec->mem));
    }

    for (Section *sec = a->sections_head; sec; sec = sec->next) {
        uint32_t size_longs = (sec->size + 3) / 4;
        put_u32(f, sec_hunk_id(sec->type));
        put_u32(f, size_longs);
        if (sec->type != SEC_BSS && size_longs > 0) {
            if (sec->bytes && sec->size > 0) {
                fwrite(sec->bytes, 1, sec->size, f);
            }
            uint32_t pad = size_longs * 4 - sec->size;
            if (pad == 2 && sec->type == SEC_CODE) {
                uint8_t nop[2] = {0x4E, 0x71};
                fwrite(nop, 1, 2, f);
            } else if (pad > 0) {
                uint8_t zeros[4] = {0, 0, 0, 0};
                fwrite(zeros, 1, pad, f);
            }
        }

        emit_reloc32(f, a, sec);
        emit_symbols(f, a, sec);
        if (a->opts.line_debug) {
            emit_line_debug(f, sec);
        }

        put_u32(f, HUNK_END);
    }

    fclose(f);
    return true;
}

const OutputBackend output_hunk_backend = {
    .name = "hunk",
    .write_file = write_hunk_obj
};

const OutputBackend output_hunkexe_backend = {
    .name = "hunkexe",
    .write_file = write_hunk_exe
};
