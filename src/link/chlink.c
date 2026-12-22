/*
 * CHlink — Clean-Room Amiga Hunk Linker (C11, zero external dependencies)
 * Drop-in compatible with: vlink -bamigahunk [-M] [-s] -o <output> <objs...>
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHLINK_VERSION "0.1.0"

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
#define HUNKF_MEMMASK  (HUNKF_CHIP | HUNKF_FAST)

#define EXT_DEF        1u
#define EXT_ABS        2u
#define EXT_REF32      129u
#define EXT_REF16      131u
#define EXT_REF8       132u
#define EXT_RELREF32   136u
#define EXT_ABSREF16   138u
#define EXT_ABSREF8    139u

/* ---- Big-endian helpers ---- */
static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFF);
    p[1] = (uint8_t)((v >> 16) & 0xFF);
    p[2] = (uint8_t)((v >> 8) & 0xFF);
    p[3] = (uint8_t)(v & 0xFF);
}

static void write_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFF);
    p[1] = (uint8_t)(v & 0xFF);
}

static void put_u32(FILE *f, uint32_t v) {
    uint8_t b[4];
    write_be32(b, v);
    fwrite(b, 1, 4, f);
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

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "chlink: fatal: out of memory\n"); exit(1); }
    return p;
}

static void *xcalloc(size_t c, size_t n) {
    void *p = calloc(c ? c : 1, n ? n : 1);
    if (!p) { fprintf(stderr, "chlink: fatal: out of memory\n"); exit(1); }
    return p;
}

static void *xrealloc(void *ptr, size_t n) {
    void *p = realloc(ptr, n ? n : 1);
    if (!p) { fprintf(stderr, "chlink: fatal: out of memory\n"); exit(1); }
    return p;
}

static char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)xmalloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}

/* ---- Data Structures ---- */
typedef struct InReloc {
    uint32_t offset;
    uint32_t target_local_hunk;
} InReloc;

typedef struct InExtRef {
    char *name;
    uint8_t ext_type;
    uint32_t *offsets;
    uint32_t count;
} InExtRef;

typedef struct InExtDef {
    char *name;
    bool is_abs;
    uint32_t value;
} InExtDef;

typedef struct InSym {
    char *name;
    uint32_t offset;
} InSym;

typedef struct InDebug {
    uint32_t *words;
    uint32_t word_count;
} InDebug;

typedef struct OutputHunk OutputHunk;

typedef struct InHunk {
    char *name;
    uint32_t type;          /* HUNK_CODE, HUNK_DATA, HUNK_BSS */
    uint32_t mem_flags;     /* HUNKF_CHIP, HUNKF_FAST, or 0 */
    uint32_t size_bytes;    /* Always multiple of 4 */
    uint8_t *data;          /* NULL for BSS */

    InReloc *relocs;
    uint32_t reloc_count, reloc_cap;

    InExtDef *ext_defs;
    uint32_t ext_def_count, ext_def_cap;

    InExtRef *ext_refs;
    uint32_t ext_ref_count, ext_ref_cap;

    InSym *syms;
    uint32_t sym_count, sym_cap;

    InDebug *debugs;
    uint32_t debug_count, debug_cap;

    /* Assigned during layout & GC */
    bool reachable;
    OutputHunk *out_hunk;
    uint32_t out_offset;
} InHunk;

typedef struct ObjUnit {
    char *filename;
    char *unit_name;
    bool is_library;
    bool included;
    InHunk **hunks;
    uint32_t hunk_count, hunk_cap;
} ObjUnit;

typedef struct OutReloc {
    uint32_t offset;
    uint32_t target_hunk;
} OutReloc;

struct OutputHunk {
    uint32_t index;
    uint32_t type;
    uint32_t mem_flags;
    uint32_t size_bytes;
    uint8_t *data;

    OutReloc *relocs;
    uint32_t reloc_count, reloc_cap;

    InSym *syms;
    uint32_t sym_count, sym_cap;

    InDebug *debugs;
    uint32_t debug_count, debug_cap;
};

typedef struct GlobalSym {
    char *name;
    uint64_t hash;
    bool is_abs;
    uint32_t value;         /* Offset in out_hunk, or absolute value */
    OutputHunk *out_hunk;
    const char *defined_in;
} GlobalSym;

typedef struct Linker {
    ObjUnit **units;
    uint32_t unit_count, unit_cap;

    OutputHunk **out_hunks;
    uint32_t out_hunk_count, out_hunk_cap;

    GlobalSym *gsyms;
    size_t gsym_cap, gsym_count;

    uint32_t error_count;
} Linker;

static uint64_t fnv1a(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (; *s; ++s) {
        h ^= (uint8_t)*s;
        h *= 1099511628211ULL;
    }
    return h ? h : 1;
}

static void gsym_grow(Linker *lk) {
    size_t ncap = lk->gsym_cap ? lk->gsym_cap * 2 : 2048;
    GlobalSym *nb = (GlobalSym *)xcalloc(ncap, sizeof(GlobalSym));
    size_t mask = ncap - 1;
    for (size_t i = 0; i < lk->gsym_cap; ++i) {
        if (lk->gsyms[i].name) {
            size_t idx = (size_t)(lk->gsyms[i].hash & mask);
            while (nb[idx].name) idx = (idx + 1) & mask;
            nb[idx] = lk->gsyms[i];
        }
    }
    free(lk->gsyms);
    lk->gsyms = nb;
    lk->gsym_cap = ncap;
}

static GlobalSym *gsym_find(const Linker *lk, const char *name) {
    if (!lk->gsyms) return NULL;
    uint64_t h = fnv1a(name);
    size_t mask = lk->gsym_cap - 1;
    size_t idx = (size_t)(h & mask);
    while (lk->gsyms[idx].name) {
        if (lk->gsyms[idx].hash == h && strcmp(lk->gsyms[idx].name, name) == 0) {
            return &lk->gsyms[idx];
        }
        idx = (idx + 1) & mask;
    }
    return NULL;
}

static bool gsym_define(Linker *lk, const char *name, bool is_abs, OutputHunk *oh, uint32_t value, const char *file) {
    if ((lk->gsym_count + 1) * 10 >= lk->gsym_cap * 7) gsym_grow(lk);
    uint64_t h = fnv1a(name);
    size_t mask = lk->gsym_cap - 1;
    size_t idx = (size_t)(h & mask);
    while (lk->gsyms[idx].name) {
        if (lk->gsyms[idx].hash == h && strcmp(lk->gsyms[idx].name, name) == 0) {
            fprintf(stderr, "chlink: error: duplicate symbol '%s' (in %s and %s)\n",
                    name, lk->gsyms[idx].defined_in, file);
            lk->error_count++;
            return false;
        }
        idx = (idx + 1) & mask;
    }
    lk->gsyms[idx].name = xstrdup(name);
    lk->gsyms[idx].hash = h;
    lk->gsyms[idx].is_abs = is_abs;
    lk->gsyms[idx].out_hunk = oh;
    lk->gsyms[idx].value = value;
    lk->gsyms[idx].defined_in = file;
    lk->gsym_count++;
    return true;
}

/* ---- Hunk Object Reader ---- */
typedef struct Reader {
    const uint8_t *buf;
    size_t len;
    size_t pos;
    const char *file;
} Reader;

static bool r_u32(Reader *r, uint32_t *out) {
    if (r->pos + 4 > r->len) return false;
    *out = read_be32(r->buf + r->pos);
    r->pos += 4;
    return true;
}

static char *r_str_longs(Reader *r, uint32_t longs) {
    size_t bytes = (size_t)longs * 4;
    if (r->pos + bytes > r->len) return NULL;
    char *s = (char *)xmalloc(bytes + 1);
    memcpy(s, r->buf + r->pos, bytes);
    s[bytes] = '\0';
    r->pos += bytes;
    return s;
}

static bool load_object_file(Linker *lk, const char *filename, bool is_library) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        fprintf(stderr, "chlink: error: cannot open '%s'\n", filename);
        lk->error_count++;
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 4) {
        fclose(f);
        fprintf(stderr, "chlink: error: '%s' is empty or truncated\n", filename);
        lk->error_count++;
        return false;
    }
    uint8_t *buf = (uint8_t *)xmalloc((size_t)sz);
    size_t nread = fread(buf, 1, (size_t)sz, f);
    fclose(f);

    Reader r = { buf, nread, 0, filename };
    ObjUnit *cur_unit = NULL;
    InHunk *cur_hunk = NULL;
    char *pending_name = NULL;

    while (r.pos < r.len) {
        uint32_t raw_id = 0;
        if (!r_u32(&r, &raw_id)) break;
        uint32_t id = raw_id & 0x3FFFFFFFu;
        uint32_t mem = raw_id & HUNKF_MEMMASK;

        if (id == HUNK_UNIT) {
            uint32_t nl = 0;
            if (!r_u32(&r, &nl)) break;
            char *uname = r_str_longs(&r, nl);
            cur_unit = (ObjUnit *)xcalloc(1, sizeof(ObjUnit));
            cur_unit->filename = xstrdup(filename);
            cur_unit->unit_name = uname ? uname : xstrdup("");
            cur_unit->is_library = is_library;
            cur_unit->included = !is_library;
            if (lk->unit_count >= lk->unit_cap) {
                lk->unit_cap = lk->unit_cap ? lk->unit_cap * 2 : 16;
                lk->units = (ObjUnit **)xrealloc(lk->units, lk->unit_cap * sizeof(ObjUnit *));
            }
            lk->units[lk->unit_count++] = cur_unit;
            cur_hunk = NULL;
        } else if (id == HUNK_NAME) {
            uint32_t nl = 0;
            if (!r_u32(&r, &nl)) break;
            free(pending_name);
            pending_name = r_str_longs(&r, nl);
        } else if (id == HUNK_CODE || id == HUNK_DATA || id == HUNK_BSS) {
            if (!cur_unit) {
                fprintf(stderr, "chlink: error: '%s' missing HUNK_UNIT\n", filename);
                lk->error_count++;
                free(buf);
                return false;
            }
            uint32_t nl = 0;
            if (!r_u32(&r, &nl)) break;
            InHunk *ih = (InHunk *)xcalloc(1, sizeof(InHunk));
            ih->name = pending_name ? pending_name : xstrdup("");
            pending_name = NULL;
            ih->type = id;
            ih->mem_flags = mem;
            ih->size_bytes = nl * 4;
            if (id != HUNK_BSS && ih->size_bytes > 0) {
                if (r.pos + ih->size_bytes > r.len) {
                    fprintf(stderr, "chlink: error: truncated hunk data in '%s'\n", filename);
                    lk->error_count++;
                    free(buf);
                    return false;
                }
                ih->data = (uint8_t *)xmalloc(ih->size_bytes);
                memcpy(ih->data, r.buf + r.pos, ih->size_bytes);
                r.pos += ih->size_bytes;
            }
            if (cur_unit->hunk_count >= cur_unit->hunk_cap) {
                cur_unit->hunk_cap = cur_unit->hunk_cap ? cur_unit->hunk_cap * 2 : 8;
                cur_unit->hunks = (InHunk **)xrealloc(cur_unit->hunks, cur_unit->hunk_cap * sizeof(InHunk *));
            }
            cur_unit->hunks[cur_unit->hunk_count++] = ih;
            cur_hunk = ih;
        } else if (id == HUNK_RELOC32) {
            for (;;) {
                uint32_t cnt = 0;
                if (!r_u32(&r, &cnt) || cnt == 0) break;
                uint32_t target = 0;
                if (!r_u32(&r, &target)) break;
                for (uint32_t i = 0; i < cnt; ++i) {
                    uint32_t off = 0;
                    if (!r_u32(&r, &off)) break;
                    if (cur_hunk) {
                        if (cur_hunk->reloc_count >= cur_hunk->reloc_cap) {
                            cur_hunk->reloc_cap = cur_hunk->reloc_cap ? cur_hunk->reloc_cap * 2 : 32;
                            cur_hunk->relocs = (InReloc *)xrealloc(cur_hunk->relocs, cur_hunk->reloc_cap * sizeof(InReloc));
                        }
                        cur_hunk->relocs[cur_hunk->reloc_count].offset = off;
                        cur_hunk->relocs[cur_hunk->reloc_count].target_local_hunk = target;
                        cur_hunk->reloc_count++;
                    }
                }
            }
        } else if (id == HUNK_EXT) {
            for (;;) {
                uint32_t hdr = 0;
                if (!r_u32(&r, &hdr) || hdr == 0) break;
                uint8_t etype = (uint8_t)((hdr >> 24) & 0xFF);
                uint32_t nl = hdr & 0x00FFFFFFu;
                char *sname = r_str_longs(&r, nl);
                if (etype < 128) {
                    uint32_t val = 0;
                    if (!r_u32(&r, &val)) { free(sname); break; }
                    if (cur_hunk && (etype == EXT_DEF || etype == EXT_ABS)) {
                        if (cur_hunk->ext_def_count >= cur_hunk->ext_def_cap) {
                            cur_hunk->ext_def_cap = cur_hunk->ext_def_cap ? cur_hunk->ext_def_cap * 2 : 16;
                            cur_hunk->ext_defs = (InExtDef *)xrealloc(cur_hunk->ext_defs, cur_hunk->ext_def_cap * sizeof(InExtDef));
                        }
                        InExtDef *d = &cur_hunk->ext_defs[cur_hunk->ext_def_count++];
                        d->name = sname;
                        d->is_abs = (etype == EXT_ABS);
                        d->value = val;
                    } else {
                        free(sname);
                    }
                } else {
                    uint32_t cnt = 0;
                    if (!r_u32(&r, &cnt)) { free(sname); break; }
                    uint32_t *offs = (uint32_t *)xmalloc(cnt * sizeof(uint32_t));
                    for (uint32_t i = 0; i < cnt; ++i) r_u32(&r, &offs[i]);
                    if (cur_hunk) {
                        if (cur_hunk->ext_ref_count >= cur_hunk->ext_ref_cap) {
                            cur_hunk->ext_ref_cap = cur_hunk->ext_ref_cap ? cur_hunk->ext_ref_cap * 2 : 16;
                            cur_hunk->ext_refs = (InExtRef *)xrealloc(cur_hunk->ext_refs, cur_hunk->ext_ref_cap * sizeof(InExtRef));
                        }
                        InExtRef *ref = &cur_hunk->ext_refs[cur_hunk->ext_ref_count++];
                        ref->name = sname;
                        ref->ext_type = etype;
                        ref->offsets = offs;
                        ref->count = cnt;
                    } else {
                        free(sname);
                        free(offs);
                    }
                }
            }
        } else if (id == HUNK_SYMBOL) {
            for (;;) {
                uint32_t nl = 0;
                if (!r_u32(&r, &nl) || nl == 0) break;
                char *sname = r_str_longs(&r, nl);
                uint32_t off = 0;
                if (!r_u32(&r, &off)) { free(sname); break; }
                if (cur_hunk) {
                    if (cur_hunk->sym_count >= cur_hunk->sym_cap) {
                        cur_hunk->sym_cap = cur_hunk->sym_cap ? cur_hunk->sym_cap * 2 : 32;
                        cur_hunk->syms = (InSym *)xrealloc(cur_hunk->syms, cur_hunk->sym_cap * sizeof(InSym));
                    }
                    cur_hunk->syms[cur_hunk->sym_count].name = sname;
                    cur_hunk->syms[cur_hunk->sym_count].offset = off;
                    cur_hunk->sym_count++;
                } else {
                    free(sname);
                }
            }
        } else if (id == HUNK_DEBUG) {
            uint32_t nl = 0;
            if (!r_u32(&r, &nl)) break;
            if (r.pos + (size_t)nl * 4 > r.len) break;
            if (cur_hunk && nl > 0) {
                if (cur_hunk->debug_count >= cur_hunk->debug_cap) {
                    cur_hunk->debug_cap = cur_hunk->debug_cap ? cur_hunk->debug_cap * 2 : 4;
                    cur_hunk->debugs = (InDebug *)xrealloc(cur_hunk->debugs, cur_hunk->debug_cap * sizeof(InDebug));
                }
                InDebug *dbg = &cur_hunk->debugs[cur_hunk->debug_count++];
                dbg->word_count = nl;
                dbg->words = (uint32_t *)xmalloc(nl * sizeof(uint32_t));
                for (uint32_t i = 0; i < nl; ++i) {
                    r_u32(&r, &dbg->words[i]);
                }
            } else {
                r.pos += (size_t)nl * 4;
            }
        } else if (id == HUNK_END) {
            cur_hunk = NULL;
        } else {
            fprintf(stderr, "chlink: error: unsupported hunk ID 0x%X in '%s'\n", id, filename);
            lk->error_count++;
            free(buf);
            return false;
        }
    }

    free(pending_name);
    free(buf);
    return true;
}

static OutputHunk *get_or_create_out_hunk(Linker *lk, uint32_t type, uint32_t mem_flags) {
    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        if (lk->out_hunks[i]->type == type && lk->out_hunks[i]->mem_flags == mem_flags) {
            return lk->out_hunks[i];
        }
    }
    OutputHunk *oh = (OutputHunk *)xcalloc(1, sizeof(OutputHunk));
    oh->index = lk->out_hunk_count;
    oh->type = type;
    oh->mem_flags = mem_flags;
    if (lk->out_hunk_count >= lk->out_hunk_cap) {
        lk->out_hunk_cap = lk->out_hunk_cap ? lk->out_hunk_cap * 2 : 8;
        lk->out_hunks = (OutputHunk **)xrealloc(lk->out_hunks, lk->out_hunk_cap * sizeof(OutputHunk *));
    }
    lk->out_hunks[lk->out_hunk_count++] = oh;
    return oh;
}

static void oh_add_reloc(OutputHunk *oh, uint32_t offset, uint32_t target_hunk) {
    if (oh->reloc_count >= oh->reloc_cap) {
        oh->reloc_cap = oh->reloc_cap ? oh->reloc_cap * 2 : 64;
        oh->relocs = (OutReloc *)xrealloc(oh->relocs, oh->reloc_cap * sizeof(OutReloc));
    }
    oh->relocs[oh->reloc_count].offset = offset;
    oh->relocs[oh->reloc_count].target_hunk = target_hunk;
    oh->reloc_count++;
}

static int hunk_type_rank(uint32_t type) {
    if (type == HUNK_CODE) return 0;
    if (type == HUNK_DATA) return 1;
    return 2; /* HUNK_BSS */
}

static bool unit_defines_sym(const ObjUnit *u, const char *name) {
    for (uint32_t h = 0; h < u->hunk_count; ++h) {
        const InHunk *ih = u->hunks[h];
        for (uint32_t d = 0; d < ih->ext_def_count; ++d) {
            if (strcmp(ih->ext_defs[d].name, name) == 0) return true;
        }
    }
    return false;
}

static bool any_included_defines(const Linker *lk, const char *name) {
    for (uint32_t u = 0; u < lk->unit_count; ++u) {
        if (lk->units[u]->included && unit_defines_sym(lk->units[u], name)) return true;
    }
    return false;
}

/* Pull in library units that satisfy unresolved external references (fixed-point) */
static void resolve_libraries(Linker *lk) {
    bool pulled = true;
    while (pulled) {
        pulled = false;
        for (uint32_t u = 0; u < lk->unit_count; ++u) {
            ObjUnit *unit = lk->units[u];
            if (!unit->included) continue;
            for (uint32_t h = 0; h < unit->hunk_count; ++h) {
                InHunk *ih = unit->hunks[h];
                for (uint32_t e = 0; e < ih->ext_ref_count; ++e) {
                    const char *sym = ih->ext_refs[e].name;
                    if (any_included_defines(lk, sym)) continue;
                    for (uint32_t lu = 0; lu < lk->unit_count; ++lu) {
                        if (!lk->units[lu]->included && lk->units[lu]->is_library &&
                            unit_defines_sym(lk->units[lu], sym)) {
                            lk->units[lu]->included = true;
                            pulled = true;
                            break;
                        }
                    }
                }
            }
        }
    }
}

/* Mark reachable input hunks starting from entry point (first included unit's hunk 0) */
static void gc_mark_reachable(Linker *lk) {
    for (uint32_t u = 0; u < lk->unit_count; ++u) {
        if (lk->units[u]->included && lk->units[u]->hunk_count > 0) {
            lk->units[u]->hunks[0]->reachable = true;
            break;
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t u = 0; u < lk->unit_count; ++u) {
            ObjUnit *unit = lk->units[u];
            if (!unit->included) continue;
            for (uint32_t h = 0; h < unit->hunk_count; ++h) {
                InHunk *ih = unit->hunks[h];
                if (!ih->reachable) continue;

                /* Internal HUNK_RELOC32 targets */
                for (uint32_t r = 0; r < ih->reloc_count; ++r) {
                    uint32_t tgt = ih->relocs[r].target_local_hunk;
                    if (tgt < unit->hunk_count && !unit->hunks[tgt]->reachable) {
                        unit->hunks[tgt]->reachable = true;
                        changed = true;
                    }
                }

                /* External references -> defining hunk */
                for (uint32_t e = 0; e < ih->ext_ref_count; ++e) {
                    const char *sym = ih->ext_refs[e].name;
                    for (uint32_t du = 0; du < lk->unit_count; ++du) {
                        ObjUnit *dunit = lk->units[du];
                        if (!dunit->included) continue;
                        for (uint32_t dh = 0; dh < dunit->hunk_count; ++dh) {
                            InHunk *dih = dunit->hunks[dh];
                            if (dih->reachable) continue;
                            for (uint32_t d = 0; d < dih->ext_def_count; ++d) {
                                if (strcmp(dih->ext_defs[d].name, sym) == 0) {
                                    dih->reachable = true;
                                    changed = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

static bool link_all(Linker *lk, bool gc_sections) {
    resolve_libraries(lk);

    if (gc_sections) {
        gc_mark_reachable(lk);
    } else {
        for (uint32_t u = 0; u < lk->unit_count; ++u) {
            if (!lk->units[u]->included) continue;
            for (uint32_t h = 0; h < lk->units[u]->hunk_count; ++h) {
                lk->units[u]->hunks[h]->reachable = true;
            }
        }
    }

    /* 1. Merge included & reachable input hunks into output hunks by (type, mem_flags) */
    for (uint32_t u = 0; u < lk->unit_count; ++u) {
        ObjUnit *unit = lk->units[u];
        if (!unit->included) continue;
        for (uint32_t h = 0; h < unit->hunk_count; ++h) {
            InHunk *ih = unit->hunks[h];
            if (!ih->reachable) continue;
            if (ih->size_bytes == 0 && ih->ext_def_count == 0 && ih->sym_count == 0) continue;
            OutputHunk *oh = get_or_create_out_hunk(lk, ih->type, ih->mem_flags);
            ih->out_hunk = oh;
            ih->out_offset = oh->size_bytes;
            oh->size_bytes += ih->size_bytes;
        }
    }

    /* Sort output hunks in canonical Amiga order: CODE -> DATA -> BSS (stable) */
    for (uint32_t i = 1; i < lk->out_hunk_count; ++i) {
        OutputHunk *key = lk->out_hunks[i];
        int key_rank = hunk_type_rank(key->type);
        uint32_t j = i;
        while (j > 0 && hunk_type_rank(lk->out_hunks[j - 1]->type) > key_rank) {
            lk->out_hunks[j] = lk->out_hunks[j - 1];
            j--;
        }
        lk->out_hunks[j] = key;
    }
    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        lk->out_hunks[i]->index = i;
    }

    /* 2. Allocate output buffers & copy section bytes, symbols, debug blocks */
    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        OutputHunk *oh = lk->out_hunks[i];
        if (oh->type != HUNK_BSS && oh->size_bytes > 0) {
            oh->data = (uint8_t *)xcalloc(1, oh->size_bytes);
        }
    }

    for (uint32_t u = 0; u < lk->unit_count; ++u) {
        ObjUnit *unit = lk->units[u];
        for (uint32_t h = 0; h < unit->hunk_count; ++h) {
            InHunk *ih = unit->hunks[h];
            OutputHunk *oh = ih->out_hunk;
            if (!oh) continue;

            if (oh->data && ih->data && ih->size_bytes > 0) {
                memcpy(oh->data + ih->out_offset, ih->data, ih->size_bytes);
            }

            /* Register exported definitions */
            for (uint32_t d = 0; d < ih->ext_def_count; ++d) {
                InExtDef *def = &ih->ext_defs[d];
                uint32_t val = def->is_abs ? def->value : (ih->out_offset + def->value);
                gsym_define(lk, def->name, def->is_abs, def->is_abs ? NULL : oh, val, unit->filename);
            }

            /* Collect HUNK_SYMBOL entries with adjusted offsets */
            for (uint32_t s = 0; s < ih->sym_count; ++s) {
                if (oh->sym_count >= oh->sym_cap) {
                    oh->sym_cap = oh->sym_cap ? oh->sym_cap * 2 : 64;
                    oh->syms = (InSym *)xrealloc(oh->syms, oh->sym_cap * sizeof(InSym));
                }
                oh->syms[oh->sym_count].name = ih->syms[s].name;
                oh->syms[oh->sym_count].offset = ih->out_offset + ih->syms[s].offset;
                oh->sym_count++;
            }

            /* Collect HUNK_DEBUG LINE blocks with adjusted base offset */
            for (uint32_t db = 0; db < ih->debug_count; ++db) {
                InDebug *in_d = &ih->debugs[db];
                if (in_d->word_count >= 3 && in_d->words[1] == 0x4C494E45u) { /* "LINE" */
                    if (oh->debug_count >= oh->debug_cap) {
                        oh->debug_cap = oh->debug_cap ? oh->debug_cap * 2 : 16;
                        oh->debugs = (InDebug *)xrealloc(oh->debugs, oh->debug_cap * sizeof(InDebug));
                    }
                    InDebug *out_d = &oh->debugs[oh->debug_count++];
                    out_d->word_count = in_d->word_count;
                    out_d->words = (uint32_t *)xmalloc(in_d->word_count * sizeof(uint32_t));
                    memcpy(out_d->words, in_d->words, in_d->word_count * sizeof(uint32_t));
                    out_d->words[0] += ih->out_offset; /* Adjust LINE base offset */
                }
            }
        }
    }

    if (lk->error_count > 0) return false;

    /* 3. Apply internal relocations and resolve external references */
    for (uint32_t u = 0; u < lk->unit_count; ++u) {
        ObjUnit *unit = lk->units[u];
        for (uint32_t h = 0; h < unit->hunk_count; ++h) {
            InHunk *ih = unit->hunks[h];
            OutputHunk *oh = ih->out_hunk;
            if (!oh || !oh->data) continue;

            /* Internal HUNK_RELOC32 */
            for (uint32_t r = 0; r < ih->reloc_count; ++r) {
                uint32_t off = ih->out_offset + ih->relocs[r].offset;
                uint32_t tgt_local = ih->relocs[r].target_local_hunk;
                if (tgt_local >= unit->hunk_count || !unit->hunks[tgt_local]->out_hunk) {
                    fprintf(stderr, "chlink: error: invalid reloc target hunk %u in '%s'\n", tgt_local, unit->filename);
                    lk->error_count++;
                    continue;
                }
                InHunk *tgt_ih = unit->hunks[tgt_local];
                uint32_t cur_val = read_be32(oh->data + off);
                write_be32(oh->data + off, cur_val + tgt_ih->out_offset);
                oh_add_reloc(oh, off, tgt_ih->out_hunk->index);
            }

            /* External references */
            for (uint32_t e = 0; e < ih->ext_ref_count; ++e) {
                InExtRef *ref = &ih->ext_refs[e];
                GlobalSym *gs = gsym_find(lk, ref->name);
                if (!gs) {
                    fprintf(stderr, "chlink: error: unresolved external symbol '%s' (referenced in %s)\n",
                            ref->name, unit->filename);
                    lk->error_count++;
                    continue;
                }

                for (uint32_t k = 0; k < ref->count; ++k) {
                    uint32_t off = ih->out_offset + ref->offsets[k];
                    if (ref->ext_type == EXT_REF32) {
                        uint32_t addend = read_be32(oh->data + off);
                        write_be32(oh->data + off, addend + gs->value);
                        if (!gs->is_abs) {
                            oh_add_reloc(oh, off, gs->out_hunk->index);
                        }
                    } else if (ref->ext_type == EXT_REF16) {
                        if (gs->is_abs || gs->out_hunk != oh) {
                            fprintf(stderr, "chlink: error: 16-bit PC-rel ref to '%s' across hunks\n", ref->name);
                            lk->error_count++;
                            continue;
                        }
                        int32_t addend = (int16_t)read_be16(oh->data + off);
                        int32_t disp = (int32_t)gs->value + addend - (int32_t)off;
                        if (disp < -32768 || disp > 32767) {
                            fprintf(stderr, "chlink: error: 16-bit PC-rel ref to '%s' out of range (%d)\n", ref->name, disp);
                            lk->error_count++;
                            continue;
                        }
                        write_be16(oh->data + off, (uint16_t)(int16_t)disp);
                    } else if (ref->ext_type == EXT_RELREF32) {
                        if (gs->is_abs || gs->out_hunk != oh) {
                            fprintf(stderr, "chlink: error: 32-bit PC-rel ref to '%s' across hunks\n", ref->name);
                            lk->error_count++;
                            continue;
                        }
                        int32_t addend = (int32_t)read_be32(oh->data + off);
                        int32_t disp = (int32_t)gs->value + addend - (int32_t)off;
                        write_be32(oh->data + off, (uint32_t)disp);
                    } else if (ref->ext_type == EXT_ABSREF16) {
                        uint16_t addend = read_be16(oh->data + off);
                        write_be16(oh->data + off, (uint16_t)(addend + gs->value));
                    } else {
                        fprintf(stderr, "chlink: error: unsupported ext ref type %u for '%s'\n", ref->ext_type, ref->name);
                        lk->error_count++;
                    }
                }
            }
        }
    }

    return lk->error_count == 0;
}

static bool write_amigahunk(const Linker *lk, const char *output_path, bool strip) {
    FILE *f = fopen(output_path, "wb");
    if (!f) {
        fprintf(stderr, "chlink: error: cannot open output file '%s'\n", output_path);
        return false;
    }

    /* HUNK_HEADER */
    put_u32(f, HUNK_HEADER);
    put_u32(f, 0); /* no resident libs */
    put_u32(f, lk->out_hunk_count);
    put_u32(f, 0);
    put_u32(f, lk->out_hunk_count > 0 ? lk->out_hunk_count - 1 : 0);

    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        OutputHunk *oh = lk->out_hunks[i];
        put_u32(f, (oh->size_bytes / 4) | oh->mem_flags);
    }

    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        OutputHunk *oh = lk->out_hunks[i];
        uint32_t disk_longs = oh->size_bytes / 4;
        if (oh->type == HUNK_DATA && oh->data) {
            while (disk_longs > 0 && read_be32(oh->data + (disk_longs - 1) * 4) == 0) {
                disk_longs--;
            }
        }
        put_u32(f, oh->type);
        put_u32(f, disk_longs);
        if (oh->type != HUNK_BSS && disk_longs > 0) {
            fwrite(oh->data, 1, (size_t)disk_longs * 4, f);
        }

        /* HUNK_RELOC32 */
        if (oh->reloc_count > 0) {
            put_u32(f, HUNK_RELOC32);
            for (uint32_t tgt = 0; tgt < lk->out_hunk_count; ++tgt) {
                uint32_t cnt = 0;
                for (uint32_t r = 0; r < oh->reloc_count; ++r) {
                    if (oh->relocs[r].target_hunk == tgt) cnt++;
                }
                if (cnt == 0) continue;
                put_u32(f, cnt);
                put_u32(f, tgt);
                for (uint32_t r = 0; r < oh->reloc_count; ++r) {
                    if (oh->relocs[r].target_hunk == tgt) {
                        put_u32(f, oh->relocs[r].offset);
                    }
                }
            }
            put_u32(f, 0);
        }

        /* HUNK_SYMBOL */
        if (!strip && oh->sym_count > 0) {
            put_u32(f, HUNK_SYMBOL);
            for (uint32_t s = 0; s < oh->sym_count; ++s) {
                put_hunk_str(f, oh->syms[s].name);
                put_u32(f, oh->syms[s].offset);
            }
            put_u32(f, 0);
        }

        /* HUNK_DEBUG */
        if (!strip) {
            for (uint32_t db = 0; db < oh->debug_count; ++db) {
                put_u32(f, HUNK_DEBUG);
                put_u32(f, oh->debugs[db].word_count);
                for (uint32_t w = 0; w < oh->debugs[db].word_count; ++w) {
                    put_u32(f, oh->debugs[db].words[w]);
                }
            }
        }

        put_u32(f, HUNK_END);
    }

    fclose(f);
    return true;
}

static void print_map(const Linker *lk) {
    printf("CHlink %s Link Map\n", CHLINK_VERSION);
    printf("Sections:\n");
    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        OutputHunk *oh = lk->out_hunks[i];
        const char *t = (oh->type == HUNK_CODE) ? "CODE" : (oh->type == HUNK_DATA ? "DATA" : "BSS");
        const char *m = (oh->mem_flags == HUNKF_CHIP) ? "CHIP" : (oh->mem_flags == HUNKF_FAST ? "FAST" : "ANY");
        printf("  Hunk %u: %-4s %-4s  size=%u (0x%X)  relocs=%u\n",
               i, t, m, oh->size_bytes, oh->size_bytes, oh->reloc_count);
    }
    printf("\nSymbols:\n");
    for (uint32_t i = 0; i < lk->out_hunk_count; ++i) {
        OutputHunk *oh = lk->out_hunks[i];
        for (uint32_t s = 0; s < oh->sym_count; ++s) {
            printf("  %u:%08X  %s\n", i, oh->syms[s].offset, oh->syms[s].name);
        }
    }
}

static void print_usage(void) {
    printf("CHlink %s — Clean-Room Amiga Hunk Linker\n", CHLINK_VERSION);
    printf("Usage: chlink [options] <obj1.o> [obj2.o ...]\n");
    printf("Options:\n");
    printf("  -o <file>         Output executable (default: a.out)\n");
    printf("  -bamigahunk       Output AmigaDOS Hunk executable (default)\n");
    printf("  -M                Print link map to stdout\n");
    printf("  -s                Strip symbol and debug hunks\n");
    printf("  -gc-sections      Garbage-collect unreachable hunks\n");
    printf("  -l<file.lib>      Link static library selectively (or pass .lib file)\n");
    printf("  -h, --help        Show this help\n");
}

static bool has_lib_ext(const char *s) {
    size_t l = strlen(s);
    if (l >= 4 && (strcmp(s + l - 4, ".lib") == 0 || strcmp(s + l - 4, ".LIB") == 0)) return true;
    if (l >= 2 && (strcmp(s + l - 2, ".a") == 0 || strcmp(s + l - 2, ".A") == 0)) return true;
    return false;
}

int main(int argc, char **argv) {
    const char *out_file = "a.out";
    bool show_map = false;
    bool strip = false;
    bool gc_sections = false;
    const char *inputs[256];
    bool input_is_lib[256];
    int input_count = 0;

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(arg, "--version") == 0) {
            printf("chlink %s\n", CHLINK_VERSION);
            return 0;
        } else if (strcmp(arg, "-o") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "chlink: error: -o requires argument\n"); return 1; }
            out_file = argv[++i];
        } else if (strcmp(arg, "-bamigahunk") == 0) {
            /* default */
        } else if (strcmp(arg, "-M") == 0) {
            show_map = true;
        } else if (strcmp(arg, "-s") == 0) {
            strip = true;
        } else if (strcmp(arg, "-gc-sections") == 0 || strcmp(arg, "--gc-sections") == 0) {
            gc_sections = true;
        } else if (strncmp(arg, "-l", 2) == 0 && arg[2] != '\0') {
            if (input_count < 256) {
                inputs[input_count] = arg + 2;
                input_is_lib[input_count] = true;
                input_count++;
            }
        } else if (arg[0] == '-') {
            fprintf(stderr, "chlink: warning: ignoring unknown option '%s'\n", arg);
        } else {
            if (input_count < 256) {
                inputs[input_count] = arg;
                input_is_lib[input_count] = has_lib_ext(arg);
                input_count++;
            }
        }
    }

    if (input_count == 0) {
        fprintf(stderr, "chlink: error: no input object files\n");
        return 1;
    }

    Linker lk;
    memset(&lk, 0, sizeof(lk));

    for (int i = 0; i < input_count; ++i) {
        if (!load_object_file(&lk, inputs[i], input_is_lib[i])) return 1;
    }

    if (!link_all(&lk, gc_sections)) return 1;
    if (!write_amigahunk(&lk, out_file, strip)) return 1;
    if (show_map) print_map(&lk);

    return 0;
}
