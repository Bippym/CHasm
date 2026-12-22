#include "../syntax.h"
#include "mot_expr.h"
#include "../../cpu/cpu.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOT_MAX_COND_DEPTH   64
#define MOT_MAX_INCLUDE_DEPTH 32
#define MOT_MAX_MACRO_DEPTH  32
#define MOT_MAX_MACRO_ARGS   36

typedef struct CondFrame {
    bool parent_active;
    bool this_active;
    bool any_taken;
    bool seen_else;
} CondFrame;

typedef struct MacroDef {
    const char *name; /* lowercased interned name */
    char **lines;
    uint32_t line_count;
    uint32_t line_cap;
    struct MacroDef *next;
} MacroDef;

typedef struct RegAlias {
    const char *name;       /* interned exact or lower name */
    char *replacement;      /* e.g. "a0" or "d0-d7/a0-a6" */
    struct RegAlias *next;
} RegAlias;

typedef struct MotState {
    Assembly *a;
    CondFrame cond_stack[MOT_MAX_COND_DEPTH];
    int cond_depth;

    MacroDef *macros;
    MacroDef *recording_macro;
    RegAlias *reg_aliases;

    bool recording_rept;
    int64_t rept_count;
    int rept_nesting;
    char **rept_lines;
    uint32_t rept_line_count;
    uint32_t rept_line_cap;

    int include_depth;
    int macro_depth;
    uint32_t unique_id_counter;
    int64_t rs_counter;
    int64_t so_counter;
    int64_t fo_counter;
} MotState;

static bool eq_nocase(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool is_label_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.' || c == '$';
}

static bool cond_is_active(const MotState *ms) {
    if (ms->cond_depth == 0) return true;
    return ms->cond_stack[ms->cond_depth - 1].this_active;
}

static void strip_comment_and_trim(char *line) {
    bool in_sq = false;
    bool in_dq = false;
    for (char *p = line; *p; ++p) {
        if (*p == '\'' && !in_dq) {
            in_sq = !in_sq;
        } else if (*p == '"' && !in_sq) {
            in_dq = !in_dq;
        } else if (*p == ';' && !in_sq && !in_dq) {
            *p = '\0';
            break;
        }
    }
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t' ||
                       line[len - 1] == '\r' || line[len - 1] == '\n')) {
        line[--len] = '\0';
    }
}

static void macro_add_line(MacroDef *m, const char *line) {
    if (m->line_count >= m->line_cap) {
        uint32_t nc = m->line_cap ? m->line_cap * 2 : 16;
        m->lines = (char **)realloc(m->lines, nc * sizeof(char *));
        m->line_cap = nc;
    }
    size_t l = strlen(line);
    char *copy = (char *)malloc(l + 1);
    memcpy(copy, line, l + 1);
    m->lines[m->line_count++] = copy;
}

static void rept_add_line(MotState *ms, const char *line) {
    if (ms->rept_line_count >= ms->rept_line_cap) {
        uint32_t nc = ms->rept_line_cap ? ms->rept_line_cap * 2 : 16;
        ms->rept_lines = (char **)realloc(ms->rept_lines, nc * sizeof(char *));
        ms->rept_line_cap = nc;
    }
    size_t l = strlen(line);
    char *copy = (char *)malloc(l + 1);
    memcpy(copy, line, l + 1);
    ms->rept_lines[ms->rept_line_count++] = copy;
}

static MacroDef *find_macro(const MotState *ms, const char *name) {
    const char *low = strpool_intern_lower(&ms->a->strpool, name);
    for (MacroDef *m = ms->macros; m; m = m->next) {
        if (m->name == low) return m;
    }
    return NULL;
}

static void free_macros(MotState *ms) {
    MacroDef *m = ms->macros;
    while (m) {
        MacroDef *next = m->next;
        for (uint32_t i = 0; i < m->line_count; ++i) free(m->lines[i]);
        free(m->lines);
        free(m);
        m = next;
    }
    ms->macros = NULL;

    RegAlias *ra = ms->reg_aliases;
    while (ra) {
        RegAlias *next = ra->next;
        free(ra->replacement);
        free(ra);
        ra = next;
    }
    ms->reg_aliases = NULL;
}

static void define_reg_alias(MotState *ms, const char *name, const char *rhs) {
    const char *interned = strpool_intern(&ms->a->strpool, name);
    for (RegAlias *ra = ms->reg_aliases; ra; ra = ra->next) {
        if (ra->name == interned) {
            free(ra->replacement);
            size_t l = strlen(rhs);
            ra->replacement = (char *)malloc(l + 1);
            memcpy(ra->replacement, rhs, l + 1);
            return;
        }
    }
    RegAlias *ra = (RegAlias *)calloc(1, sizeof(RegAlias));
    ra->name = interned;
    size_t l = strlen(rhs);
    ra->replacement = (char *)malloc(l + 1);
    memcpy(ra->replacement, rhs, l + 1);
    ra->next = ms->reg_aliases;
    ms->reg_aliases = ra;
}

static const char *find_reg_alias(const MotState *ms, const char *tok, size_t len) {
    if (!ms->reg_aliases) return NULL;
    char buf[256];
    if (len >= sizeof(buf)) return NULL;
    memcpy(buf, tok, len);
    buf[len] = '\0';
    const char *interned = strpool_intern(&ms->a->strpool, buf);
    for (const RegAlias *ra = ms->reg_aliases; ra; ra = ra->next) {
        if (ra->name == interned) return ra->replacement;
    }
    return NULL;
}

/* Substitute equr / reg aliases as whole identifiers inside an operand string */
static void substitute_reg_aliases(const MotState *ms, const char *src, char *dst, size_t dst_cap) {
    if (!ms->reg_aliases) {
        strncpy(dst, src, dst_cap - 1);
        dst[dst_cap - 1] = '\0';
        return;
    }
    size_t out = 0;
    bool in_sq = false, in_dq = false;
    for (const char *p = src; *p && out + 1 < dst_cap; ) {
        if (*p == '\'' && !in_dq) { in_sq = !in_sq; dst[out++] = *p++; continue; }
        if (*p == '"' && !in_sq)  { in_dq = !in_dq; dst[out++] = *p++; continue; }
        if (!in_sq && !in_dq && (isalpha((unsigned char)*p) || *p == '_')) {
            const char *st = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            size_t tlen = (size_t)(p - st);
            const char *rep = find_reg_alias(ms, st, tlen);
            if (rep) {
                size_t rlen = strlen(rep);
                if (out + rlen < dst_cap) { memcpy(dst + out, rep, rlen); out += rlen; }
            } else {
                if (out + tlen < dst_cap) { memcpy(dst + out, st, tlen); out += tlen; }
            }
        } else {
            dst[out++] = *p++;
        }
    }
    dst[out] = '\0';
}

static void define_label(Assembly *a, const char *raw_name, SourceLoc loc) {
    bool is_local = false;
    const char *resolved = symtab_resolve_name(&a->symtab, raw_name, &is_local);
    if (!is_local) {
        a->symtab.current_global = resolved;
    }

    Symbol *sym = symtab_get_or_create(&a->symtab, resolved);
    if (sym->flags & SYM_FLAG_DEFINED) {
        diag_error(&a->diag, loc, "symbol '%s' already defined", raw_name);
        return;
    }
    sym->kind = SYM_LABEL;
    sym->flags |= SYM_FLAG_DEFINED;
    if (is_local) sym->flags |= SYM_FLAG_LOCAL;
    sym->def_loc = loc;

    Section *sec = asm_ensure_section(a);
    Atom *at = asm_add_atom(a, sec, ATOM_LABEL, loc);
    at->u.label.sym = sym;
}

static void define_equ_or_set(Assembly *a, const char *raw_name, bool is_set, const char *rhs, SourceLoc loc) {
    const char *p = rhs;
    Expr *expr = mot_parse_expr(a, &p, loc);
    if (!expr) return;
    mot_skip_ws(&p);
    if (*p != '\0') {
        diag_error(&a->diag, loc, "unexpected trailing tokens '%s' in equ/set", p);
        return;
    }

    bool is_local = false;
    const char *resolved = symtab_resolve_name(&a->symtab, raw_name, &is_local);
    Symbol *sym = symtab_get_or_create(&a->symtab, resolved);
    if (!is_set && (sym->flags & SYM_FLAG_DEFINED)) {
        diag_error(&a->diag, loc, "symbol '%s' already defined", raw_name);
        return;
    }

    sym->kind = is_set ? SYM_SET : SYM_EQU;
    sym->flags |= SYM_FLAG_DEFINED;
    if (is_local) sym->flags |= SYM_FLAG_LOCAL;
    sym->def_loc = loc;

    ExprVal ev;
    if (expr_eval(expr, a->current_section, 0, &ev) && ev.kind == VAL_CONST) {
        sym->value = ev.val;
        sym->expr = NULL;
    } else if (is_set) {
        diag_error(&a->diag, loc, "'set' requires a constant expression");
    } else {
        sym->expr = expr;
    }
}

static void update_counter_sym(Assembly *a, const char *name, int64_t val) {
    Symbol *sym = symtab_get_or_create(&a->symtab, name);
    sym->kind = SYM_SET;
    sym->flags |= SYM_FLAG_DEFINED;
    sym->value = val;
}

static void update_rs_sym(MotState *ms) { update_counter_sym(ms->a, "__RS", ms->rs_counter); }
static void update_so_sym(MotState *ms) { update_counter_sym(ms->a, "__SO", ms->so_counter); }
static void update_fo_sym(MotState *ms) { update_counter_sym(ms->a, "__FO", ms->fo_counter); }

static uint8_t parse_size_width(const char *suffix, uint8_t default_width) {
    if (!suffix || !*suffix) return default_width;
    if (eq_nocase(suffix, "b")) return 1;
    if (eq_nocase(suffix, "w")) return 2;
    if (eq_nocase(suffix, "l") || eq_nocase(suffix, "s")) return 4;
    if (eq_nocase(suffix, "d") || eq_nocase(suffix, "q")) return 8;
    if (eq_nocase(suffix, "x") || eq_nocase(suffix, "p")) return 12;
    return 0;
}

static bool handle_dc_float(Assembly *a, bool is_double, const char *ops, SourceLoc loc) {
    Section *sec = asm_ensure_section(a);
    const char *p = ops;
    for (;;) {
        mot_skip_ws(&p);
        if (*p == '\0') break;
        char *endp = NULL;
        double dv = strtod(p, &endp);
        if (!endp || endp == p) {
            diag_error(&a->diag, loc, "invalid floating-point constant in dc.s/dc.d");
            return false;
        }
        p = endp;
        if (is_double) {
            uint64_t bits = 0;
            memcpy(&bits, &dv, 8);
            uint8_t *buf = (uint8_t *)arena_alloc_aligned(&a->arena, 8, 1);
            for (int i = 0; i < 8; ++i) buf[i] = (uint8_t)((bits >> ((7 - i) * 8)) & 0xFF);
            Atom *at = asm_add_atom(a, sec, ATOM_DATA_BYTES, loc);
            at->u.data_bytes.bytes = buf;
            at->u.data_bytes.len = 8;
        } else {
            float fv = (float)dv;
            uint32_t bits = 0;
            memcpy(&bits, &fv, 4);
            uint8_t *buf = (uint8_t *)arena_alloc_aligned(&a->arena, 4, 1);
            for (int i = 0; i < 4; ++i) buf[i] = (uint8_t)((bits >> ((3 - i) * 8)) & 0xFF);
            Atom *at = asm_add_atom(a, sec, ATOM_DATA_BYTES, loc);
            at->u.data_bytes.bytes = buf;
            at->u.data_bytes.len = 4;
        }
        mot_skip_ws(&p);
        if (*p == ',') p++;
        else if (*p == '\0') break;
        else { diag_error(&a->diag, loc, "expected ',' in dc.s/dc.d"); return false; }
    }
    return true;
}

static bool handle_dc(Assembly *a, uint8_t width, const char *ops, SourceLoc loc) {
    Section *sec = asm_ensure_section(a);
    const char *p = ops;

    Expr *expr_buf[256];
    uint32_t expr_count = 0;

    for (;;) {
        mot_skip_ws(&p);
        if (*p == '\0') break;

        if (width == 1 && (*p == '"' || *p == '\'')) {
            char quote = *p++;
            const char *start = p;
            while (*p && *p != quote) p++;
            if (*p != quote) {
                diag_error(&a->diag, loc, "unterminated string literal in dc.b");
                return false;
            }
            uint32_t slen = (uint32_t)(p - start);
            p++;

            if (expr_count > 0) {
                Atom *at = asm_add_atom(a, sec, ATOM_DATA_EXPR, loc);
                at->u.data_expr.width = width;
                at->u.data_expr.count = expr_count;
                at->u.data_expr.items = (Expr **)arena_alloc(&a->arena, expr_count * sizeof(Expr *));
                memcpy(at->u.data_expr.items, expr_buf, expr_count * sizeof(Expr *));
                expr_count = 0;
            }

            if (slen > 0) {
                uint8_t *copy = (uint8_t *)arena_alloc_aligned(&a->arena, slen, 1);
                memcpy(copy, start, slen);
                Atom *at = asm_add_atom(a, sec, ATOM_DATA_BYTES, loc);
                at->u.data_bytes.bytes = copy;
                at->u.data_bytes.len = slen;
            }
        } else {
            Expr *e = mot_parse_expr(a, &p, loc);
            if (!e) return false;
            if (expr_count >= 256) {
                Atom *at = asm_add_atom(a, sec, ATOM_DATA_EXPR, loc);
                at->u.data_expr.width = width;
                at->u.data_expr.count = expr_count;
                at->u.data_expr.items = (Expr **)arena_alloc(&a->arena, expr_count * sizeof(Expr *));
                memcpy(at->u.data_expr.items, expr_buf, expr_count * sizeof(Expr *));
                expr_count = 0;
            }
            expr_buf[expr_count++] = e;
        }

        mot_skip_ws(&p);
        if (*p == ',') {
            p++;
        } else if (*p == '\0') {
            break;
        } else {
            diag_error(&a->diag, loc, "expected ',' in dc directive near '%s'", p);
            return false;
        }
    }

    if (expr_count > 0) {
        Atom *at = asm_add_atom(a, sec, ATOM_DATA_EXPR, loc);
        at->u.data_expr.width = width;
        at->u.data_expr.count = expr_count;
        at->u.data_expr.items = (Expr **)arena_alloc(&a->arena, expr_count * sizeof(Expr *));
        memcpy(at->u.data_expr.items, expr_buf, expr_count * sizeof(Expr *));
    }
    return true;
}

static bool handle_ds_or_dcb(Assembly *a, uint8_t width, bool is_dcb, const char *ops, SourceLoc loc) {
    Section *sec = asm_ensure_section(a);
    const char *p = ops;
    Expr *count_expr = mot_parse_expr(a, &p, loc);
    if (!count_expr) return false;

    Expr *fill_expr = NULL;
    mot_skip_ws(&p);
    if (*p == ',') {
        p++;
        fill_expr = mot_parse_expr(a, &p, loc);
        if (!fill_expr) return false;
    } else if (is_dcb) {
        fill_expr = expr_make_int(&a->arena, 0);
    }

    Atom *at = asm_add_atom(a, sec, ATOM_SPACE, loc);
    at->u.space.count_expr = count_expr;
    at->u.space.fill_expr = fill_expr;
    at->u.space.width = width;
    return true;
}

static bool handle_section(Assembly *a, const char *ops, SourceLoc loc) {
    const char *p = ops;
    mot_skip_ws(&p);

    char name[128] = "CODE";
    SectionType type = SEC_CODE;
    SectionMem mem = MEM_ANY;

    if (*p == '"' || *p == '\'') {
        char q = *p++;
        size_t i = 0;
        while (*p && *p != q && i + 1 < sizeof(name)) name[i++] = *p++;
        name[i] = '\0';
        if (*p == q) p++;
    } else {
        size_t i = 0;
        while (*p && *p != ',' && *p != ' ' && *p != '\t' && i + 1 < sizeof(name)) name[i++] = *p++;
        name[i] = '\0';
    }

    mot_skip_ws(&p);
    if (*p == ',') {
        p++;
        mot_skip_ws(&p);
        char tok[64];
        size_t i = 0;
        while (*p && *p != ',' && *p != ' ' && *p != '\t' && i + 1 < sizeof(tok)) tok[i++] = *p++;
        tok[i] = '\0';

        if (eq_nocase(tok, "code") || eq_nocase(tok, "text")) { type = SEC_CODE; }
        else if (eq_nocase(tok, "code_c")) { type = SEC_CODE; mem = MEM_CHIP; }
        else if (eq_nocase(tok, "code_f")) { type = SEC_CODE; mem = MEM_FAST; }
        else if (eq_nocase(tok, "data"))   { type = SEC_DATA; }
        else if (eq_nocase(tok, "data_c")) { type = SEC_DATA; mem = MEM_CHIP; }
        else if (eq_nocase(tok, "data_f")) { type = SEC_DATA; mem = MEM_FAST; }
        else if (eq_nocase(tok, "bss"))    { type = SEC_BSS; }
        else if (eq_nocase(tok, "bss_c"))  { type = SEC_BSS; mem = MEM_CHIP; }
        else if (eq_nocase(tok, "bss_f"))  { type = SEC_BSS; mem = MEM_FAST; }
        else {
            diag_error(&a->diag, loc, "unknown section type '%s'", tok);
            return false;
        }
    }

    mot_skip_ws(&p);
    if (*p == ',') {
        p++;
        mot_skip_ws(&p);
        char tok[64];
        size_t i = 0;
        while (*p && *p != ',' && *p != ' ' && *p != '\t' && i + 1 < sizeof(tok)) tok[i++] = *p++;
        tok[i] = '\0';

        if (eq_nocase(tok, "chip") || eq_nocase(tok, "code_c") || eq_nocase(tok, "data_c") || eq_nocase(tok, "bss_c")) {
            mem = MEM_CHIP;
        } else if (eq_nocase(tok, "fast")) {
            mem = MEM_FAST;
        } else if (eq_nocase(tok, "public") || eq_nocase(tok, "any")) {
            mem = MEM_ANY;
        }
    }

    asm_get_or_create_section(a, name, type, mem);
    return true;
}

static bool handle_sym_list(Assembly *a, const char *ops, bool is_export, SourceLoc loc) {
    const char *p = ops;
    for (;;) {
        mot_skip_ws(&p);
        if (*p == '\0') break;
        const char *start = p;
        while (*p && *p != ',' && *p != ' ' && *p != '\t') p++;
        size_t len = (size_t)(p - start);
        if (len == 0) {
            diag_error(&a->diag, loc, "expected symbol name in xdef/xref");
            return false;
        }
        char buf[256];
        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
        memcpy(buf, start, len);
        buf[len] = '\0';

        Symbol *sym = symtab_get_or_create(&a->symtab, buf);
        if (is_export) {
            sym->flags |= SYM_FLAG_EXPORT;
        } else if (sym->kind == SYM_UNDEF) {
            sym->kind = SYM_EXTERN;
        }

        mot_skip_ws(&p);
        if (*p == ',') p++;
        else if (*p == '\0') break;
        else {
            diag_error(&a->diag, loc, "expected ',' in symbol list");
            return false;
        }
    }
    return true;
}

static FILE *open_search_file(const Assembly *a, const char *cur_file, const char *rel_path, char *resolved_out, size_t out_cap) {
    /* 1. Try relative to current file's directory */
    if (cur_file) {
        const char *slash1 = strrchr(cur_file, '/');
        const char *slash2 = strrchr(cur_file, '\\');
        const char *slash = (slash1 > slash2) ? slash1 : slash2;
        if (slash) {
            size_t dlen = (size_t)(slash - cur_file + 1);
            if (dlen + strlen(rel_path) + 1 < out_cap) {
                memcpy(resolved_out, cur_file, dlen);
                strcpy(resolved_out + dlen, rel_path);
                FILE *f = fopen(resolved_out, "rb");
                if (f) return f;
            }
        }
    }

    /* 2. Try -I include directories */
    for (uint32_t i = 0; i < a->opts.include_dir_count; ++i) {
        const char *dir = a->opts.include_dirs[i];
        snprintf(resolved_out, out_cap, "%s/%s", dir, rel_path);
        FILE *f = fopen(resolved_out, "rb");
        if (f) return f;
    }

    /* 3. Try as-is (CWD or absolute path) */
    snprintf(resolved_out, out_cap, "%s", rel_path);
    return fopen(resolved_out, "rb");
}

static void extract_filename_arg(const char **p, char *out, size_t cap) {
    mot_skip_ws(p);
    size_t i = 0;
    if (**p == '"' || **p == '\'') {
        char q = *(*p)++;
        while (**p && **p != q && i + 1 < cap) out[i++] = *(*p)++;
        if (**p == q) (*p)++;
    } else {
        while (**p && **p != ',' && **p != ' ' && **p != '\t' && i + 1 < cap) out[i++] = *(*p)++;
    }
    out[i] = '\0';
}

static bool parse_line_internal(MotState *ms, char *line, SourceLoc loc, bool *stop_file, bool *stop_macro);
static bool parse_buffer_internal(MotState *ms, const char *filename, const char *src, size_t len);

static bool handle_include(MotState *ms, const char *ops, SourceLoc loc) {
    if (ms->include_depth >= MOT_MAX_INCLUDE_DEPTH) {
        diag_error(&ms->a->diag, loc, "maximum include depth (%d) exceeded", MOT_MAX_INCLUDE_DEPTH);
        return false;
    }
    const char *p = ops;
    char fname[512];
    extract_filename_arg(&p, fname, sizeof(fname));
    if (fname[0] == '\0') {
        diag_error(&ms->a->diag, loc, "missing filename in include");
        return false;
    }

    char resolved[1024];
    FILE *f = open_search_file(ms->a, loc.file, fname, resolved, sizeof(resolved));
    if (!f) {
        diag_error(&ms->a->diag, loc, "cannot open include file '%s'", fname);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)sz + 1);
    size_t nread = fread(buf, 1, (size_t)sz, f);
    buf[nread] = '\0';
    fclose(f);

    ms->include_depth++;
    bool ok = parse_buffer_internal(ms, resolved, buf, nread);
    ms->include_depth--;
    free(buf);
    return ok;
}

static bool handle_incbin(MotState *ms, const char *ops, SourceLoc loc) {
    const char *p = ops;
    char fname[512];
    extract_filename_arg(&p, fname, sizeof(fname));
    if (fname[0] == '\0') {
        diag_error(&ms->a->diag, loc, "missing filename in incbin");
        return false;
    }

    int64_t skip = 0;
    int64_t maxlen = -1;
    mot_skip_ws(&p);
    if (*p == ',') {
        p++;
        Expr *se = mot_parse_expr(ms->a, &p, loc);
        ExprVal sv;
        if (!se || !expr_eval(se, ms->a->current_section, 0, &sv) || sv.kind != VAL_CONST) {
            diag_error(&ms->a->diag, loc, "incbin offset must be constant");
            return false;
        }
        skip = sv.val;
        mot_skip_ws(&p);
        if (*p == ',') {
            p++;
            Expr *le = mot_parse_expr(ms->a, &p, loc);
            ExprVal lv;
            if (!le || !expr_eval(le, ms->a->current_section, 0, &lv) || lv.kind != VAL_CONST) {
                diag_error(&ms->a->diag, loc, "incbin length must be constant");
                return false;
            }
            maxlen = lv.val;
        }
    }

    char resolved[1024];
    FILE *f = open_search_file(ms->a, loc.file, fname, resolved, sizeof(resolved));
    if (!f) {
        diag_error(&ms->a->diag, loc, "cannot open incbin file '%s'", fname);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (skip < 0 || skip > sz) {
        fclose(f);
        diag_error(&ms->a->diag, loc, "incbin offset out of range");
        return false;
    }
    long avail = sz - (long)skip;
    long to_read = (maxlen >= 0 && maxlen < avail) ? (long)maxlen : avail;
    fseek(f, (long)skip, SEEK_SET);

    if (to_read > 0) {
        uint8_t *data = (uint8_t *)arena_alloc_aligned(&ms->a->arena, (size_t)to_read, 1);
        size_t nread = fread(data, 1, (size_t)to_read, f);
        Section *sec = asm_ensure_section(ms->a);
        Atom *at = asm_add_atom(ms->a, sec, ATOM_DATA_BYTES, loc);
        at->u.data_bytes.bytes = data;
        at->u.data_bytes.len = (uint32_t)nread;
    }
    fclose(f);
    return true;
}

static bool eval_cond(MotState *ms, const char *base, const char *ops, SourceLoc loc, bool *result_out) {
    Assembly *a = ms->a;
    if (eq_nocase(base, "ifd") || eq_nocase(base, "ifnd")) {
        const char *p = ops;
        mot_skip_ws(&p);
        const char *start = p;
        while (*p && is_label_char(*p)) p++;
        char name[256];
        size_t len = (size_t)(p - start);
        if (len >= sizeof(name)) len = sizeof(name) - 1;
        memcpy(name, start, len);
        name[len] = '\0';
        Symbol *s = symtab_find(&a->symtab, name);
        bool is_def = (s != NULL && (s->flags & SYM_FLAG_DEFINED) != 0);
        *result_out = eq_nocase(base, "ifd") ? is_def : !is_def;
        return true;
    }

    if (eq_nocase(base, "ifc") || eq_nocase(base, "ifnc")) {
        char s1[256] = {0}, s2[256] = {0};
        const char *p = ops;
        extract_filename_arg(&p, s1, sizeof(s1));
        mot_skip_ws(&p);
        if (*p == ',') p++;
        extract_filename_arg(&p, s2, sizeof(s2));
        bool eq = (strcmp(s1, s2) == 0);
        *result_out = eq_nocase(base, "ifc") ? eq : !eq;
        return true;
    }

    if (eq_nocase(base, "ifb") || eq_nocase(base, "ifnb")) {
        const char *p = ops;
        mot_skip_ws(&p);
        bool blank = (*p == '\0');
        *result_out = eq_nocase(base, "ifb") ? blank : !blank;
        return true;
    }
    if (eq_nocase(base, "ifp1")) { *result_out = true; return true; }
    if (eq_nocase(base, "ifp2")) { *result_out = false; return true; }

    const char *p = ops;
    Expr *e = mot_parse_expr(a, &p, loc);
    ExprVal ev;
    if (!e || !expr_eval(e, a->current_section, 0, &ev) || ev.kind != VAL_CONST) {
        diag_error(&a->diag, loc, "conditional expression must be constant");
        *result_out = false;
        return false;
    }

    if (eq_nocase(base, "ifeq"))      *result_out = (ev.val == 0);
    else if (eq_nocase(base, "ifne") || eq_nocase(base, "if")) *result_out = (ev.val != 0);
    else if (eq_nocase(base, "ifgt")) *result_out = (ev.val >  0);
    else if (eq_nocase(base, "ifge") || eq_nocase(base, "ifpl")) *result_out = (ev.val >= 0);
    else if (eq_nocase(base, "iflt") || eq_nocase(base, "ifmi")) *result_out = (ev.val <  0);
    else if (eq_nocase(base, "ifle")) *result_out = (ev.val <= 0);
    else return false;
    return true;
}

static bool is_if_directive(const char *base) {
    return eq_nocase(base, "if") || eq_nocase(base, "ifd") || eq_nocase(base, "ifnd") ||
           eq_nocase(base, "ifeq") || eq_nocase(base, "ifne") ||
           eq_nocase(base, "ifgt") || eq_nocase(base, "ifge") ||
           eq_nocase(base, "iflt") || eq_nocase(base, "ifle") ||
           eq_nocase(base, "ifmi") || eq_nocase(base, "ifpl") ||
           eq_nocase(base, "ifb")  || eq_nocase(base, "ifnb") ||
           eq_nocase(base, "ifp1") || eq_nocase(base, "ifp2") ||
           eq_nocase(base, "ifc")  || eq_nocase(base, "ifnc");
}

static int parse_macro_args(const char *ops, char args[MOT_MAX_MACRO_ARGS][256]) {
    const char *p = ops;
    mot_skip_ws(&p);
    if (*p == '\0') return 0;

    int count = 0;
    while (*p && count < MOT_MAX_MACRO_ARGS) {
        mot_skip_ws(&p);
        char *dst = args[count];
        size_t len = 0;
        if (*p == '<') {
            /* Angle-bracketed argument <a,b> */
            p++;
            int depth = 1;
            while (*p && depth > 0) {
                if (*p == '<') depth++;
                else if (*p == '>') { depth--; if (depth == 0) { p++; break; } }
                if (len < 255) dst[len++] = *p;
                p++;
            }
            dst[len] = '\0';
            mot_skip_ws(&p);
            if (*p == ',') p++;
        } else {
            bool in_sq = false, in_dq = false;
            int depth = 0;
            while (*p) {
                if (*p == '\'' && !in_dq) in_sq = !in_sq;
                else if (*p == '"' && !in_sq) in_dq = !in_dq;
                else if (!in_sq && !in_dq) {
                    if (*p == '(') depth++;
                    else if (*p == ')') depth--;
                    else if (*p == ',' && depth == 0) { p++; break; }
                }
                if (len < 255) dst[len++] = *p;
                p++;
            }
            while (len > 0 && (dst[len - 1] == ' ' || dst[len - 1] == '\t')) len--;
            dst[len] = '\0';
        }
        count++;
    }
    return count;
}

static void expand_macro_line(const char *src, const char *qual, char args[MOT_MAX_MACRO_ARGS][256],
                              int nargs, uint32_t uid, char *dst, size_t dst_cap) {
    size_t out = 0;
    for (const char *p = src; *p && out + 1 < dst_cap; ) {
        if (*p == '\\') {
            p++;
            if (*p == '@') {
                p++;
                char ubuf[32];
                snprintf(ubuf, sizeof(ubuf), "_%04u", uid);
                size_t ul = strlen(ubuf);
                if (out + ul < dst_cap) { memcpy(dst + out, ubuf, ul); out += ul; }
            } else if (*p == '0') {
                p++;
                if (qual) {
                    size_t ql = strlen(qual);
                    if (out + ql < dst_cap) { memcpy(dst + out, qual, ql); out += ql; }
                }
            } else if (*p == '#') {
                p++;
                char nbuf[16];
                snprintf(nbuf, sizeof(nbuf), "%d", nargs);
                size_t nl = strlen(nbuf);
                if (out + nl < dst_cap) { memcpy(dst + out, nbuf, nl); out += nl; }
            } else if (*p >= '1' && *p <= '9') {
                int idx = (*p - '1');
                p++;
                if (idx < nargs) {
                    size_t al = strlen(args[idx]);
                    if (out + al < dst_cap) { memcpy(dst + out, args[idx], al); out += al; }
                }
            } else if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) {
                int idx = 9 + (tolower((unsigned char)*p) - 'a');
                p++;
                if (idx < nargs) {
                    size_t al = strlen(args[idx]);
                    if (out + al < dst_cap) { memcpy(dst + out, args[idx], al); out += al; }
                }
            } else if (*p == '\\') {
                p++;
                dst[out++] = '\\';
            } else {
                dst[out++] = '\\';
                if (*p && out + 1 < dst_cap) dst[out++] = *p++;
            }
        } else {
            dst[out++] = *p++;
        }
    }
    dst[out] = '\0';
}

static bool invoke_macro(MotState *ms, MacroDef *m, const char *qual, const char *ops, SourceLoc loc) {
    if (ms->macro_depth >= MOT_MAX_MACRO_DEPTH) {
        diag_error(&ms->a->diag, loc, "maximum macro nesting depth (%d) exceeded", MOT_MAX_MACRO_DEPTH);
        return false;
    }

    char args[MOT_MAX_MACRO_ARGS][256];
    int nargs = parse_macro_args(ops, args);
    uint32_t uid = ++ms->unique_id_counter;

    /* Set NARG built-in symbol */
    Symbol *narg_sym = symtab_get_or_create(&ms->a->symtab, "NARG");
    int64_t prev_narg = narg_sym->value;
    bool prev_narg_def = (narg_sym->flags & SYM_FLAG_DEFINED) != 0;
    narg_sym->kind = SYM_SET;
    narg_sym->flags |= SYM_FLAG_DEFINED;
    narg_sym->value = nargs;

    ms->macro_depth++;
    bool stop_file = false;
    bool stop_macro = false;
    char exp_buf[4096];

    for (uint32_t i = 0; i < m->line_count && !stop_file && !stop_macro; ++i) {
        expand_macro_line(m->lines[i], qual, args, nargs, uid, exp_buf, sizeof(exp_buf));
        parse_line_internal(ms, exp_buf, loc, &stop_file, &stop_macro);
    }

    ms->macro_depth--;
    narg_sym->value = prev_narg;
    if (!prev_narg_def) narg_sym->flags &= ~SYM_FLAG_DEFINED;
    return true;
}

static bool parse_line_internal(MotState *ms, char *line, SourceLoc loc, bool *stop_file, bool *stop_macro) {
    Assembly *a = ms->a;

    /* If recording a macro body, capture raw lines until 'endm' */
    if (ms->recording_macro) {
        char probe[4096];
        strncpy(probe, line, sizeof(probe) - 1);
        probe[sizeof(probe) - 1] = '\0';
        strip_comment_and_trim(probe);
        const char *tp = probe;
        mot_skip_ws(&tp);
        if (eq_nocase(tp, "endm")) {
            ms->recording_macro = NULL;
            return true;
        }
        macro_add_line(ms->recording_macro, line);
        return true;
    }

    /* If recording a rept block, capture raw lines until matching 'endr' */
    if (ms->recording_rept) {
        char probe[4096];
        strncpy(probe, line, sizeof(probe) - 1);
        probe[sizeof(probe) - 1] = '\0';
        strip_comment_and_trim(probe);
        const char *tp = probe;
        mot_skip_ws(&tp);
        char kw[32];
        size_t kl = 0;
        while (*tp && *tp != ' ' && *tp != '\t' && kl + 1 < sizeof(kw)) kw[kl++] = *tp++;
        kw[kl] = '\0';

        if (eq_nocase(kw, "rept")) {
            ms->rept_nesting++;
            rept_add_line(ms, line);
            return true;
        }
        if (eq_nocase(kw, "endr")) {
            if (ms->rept_nesting > 0) {
                ms->rept_nesting--;
                rept_add_line(ms, line);
                return true;
            }
            /* Replay recorded rept lines */
            ms->recording_rept = false;
            int64_t cnt = ms->rept_count;
            char **saved_lines = ms->rept_lines;
            uint32_t saved_count = ms->rept_line_count;
            ms->rept_lines = NULL;
            ms->rept_line_count = 0;
            ms->rept_line_cap = 0;

            char run_buf[4096];
            for (int64_t r = 0; r < cnt && !*stop_file && !*stop_macro; ++r) {
                for (uint32_t i = 0; i < saved_count && !*stop_file && !*stop_macro; ++i) {
                    strncpy(run_buf, saved_lines[i], sizeof(run_buf) - 1);
                    run_buf[sizeof(run_buf) - 1] = '\0';
                    parse_line_internal(ms, run_buf, loc, stop_file, stop_macro);
                }
            }
            for (uint32_t i = 0; i < saved_count; ++i) free(saved_lines[i]);
            free(saved_lines);
            return true;
        }
        rept_add_line(ms, line);
        return true;
    }

    /* Column-0 '*' is a full-line comment */
    if (line[0] == '*') return true;

    strip_comment_and_trim(line);
    if (line[0] == '\0') return true;

    const char *p = line;
    char label_buf[256] = {0};
    bool has_label = false;

    /* Check for label at column 0 */
    if (*p != ' ' && *p != '\t') {
        const char *start = p;
        while (*p && is_label_char(*p)) p++;
        size_t len = (size_t)(p - start);
        if (len > 0 && len < sizeof(label_buf)) {
            memcpy(label_buf, start, len);
            label_buf[len] = '\0';
            has_label = true;
            if (*p == ':') p++;
        }
    } else {
        mot_skip_ws(&p);
        const char *probe = p;
        while (*probe && is_label_char(*probe)) probe++;
        if (probe > p && *probe == ':') {
            size_t len = (size_t)(probe - p);
            if (len < sizeof(label_buf)) {
                memcpy(label_buf, p, len);
                label_buf[len] = '\0';
                has_label = true;
                p = probe + 1;
            }
        }
    }

    mot_skip_ws(&p);

    /* If we're in an inactive conditional branch, ONLY process if/else/endc/endif */
    if (!cond_is_active(ms)) {
        const char *tok = has_label && *p == '\0' ? label_buf : p;
        char kw[64];
        size_t kl = 0;
        while (*tok && *tok != ' ' && *tok != '\t' && kl + 1 < sizeof(kw)) kw[kl++] = *tok++;
        kw[kl] = '\0';

        if (is_if_directive(kw)) {
            if (ms->cond_depth < MOT_MAX_COND_DEPTH) {
                CondFrame *cf = &ms->cond_stack[ms->cond_depth++];
                cf->parent_active = false;
                cf->this_active = false;
                cf->any_taken = true;
                cf->seen_else = false;
            }
        } else if (eq_nocase(kw, "else")) {
            if (ms->cond_depth > 0) {
                CondFrame *cf = &ms->cond_stack[ms->cond_depth - 1];
                if (cf->parent_active && !cf->seen_else) {
                    cf->seen_else = true;
                    cf->this_active = !cf->any_taken;
                    cf->any_taken = true;
                }
            }
        } else if (eq_nocase(kw, "endc") || eq_nocase(kw, "endif")) {
            if (ms->cond_depth > 0) ms->cond_depth--;
        }
        return true;
    }

    /* Check if column-0 token without ':' is actually a standalone directive like 'else' or 'endc' */
    if (has_label && *p == '\0') {
        if (eq_nocase(label_buf, "else")) {
            if (ms->cond_depth == 0) { diag_error(&a->diag, loc, "'else' without matching 'if'"); return false; }
            CondFrame *cf = &ms->cond_stack[ms->cond_depth - 1];
            cf->seen_else = true;
            cf->this_active = false;
            return true;
        }
        if (eq_nocase(label_buf, "endc") || eq_nocase(label_buf, "endif")) {
            if (ms->cond_depth == 0) { diag_error(&a->diag, loc, "'endc' without matching 'if'"); return false; }
            ms->cond_depth--;
            return true;
        }
        if (eq_nocase(label_buf, "end")) { *stop_file = true; return true; }
        if (eq_nocase(label_buf, "mexit")) { *stop_macro = true; return true; }
        if (eq_nocase(label_buf, "rsreset")) { ms->rs_counter = 0; update_rs_sym(ms); return true; }
        if (eq_nocase(label_buf, "rseven")) { if (ms->rs_counter & 1) ms->rs_counter++; update_rs_sym(ms); return true; }
        if (eq_nocase(label_buf, "clrso")) { ms->so_counter = 0; update_so_sym(ms); return true; }
        if (eq_nocase(label_buf, "clrfo")) { ms->fo_counter = 0; update_fo_sym(ms); return true; }
        define_label(a, label_buf, loc);
        return true;
    }

    /* Check for '=' assignment */
    if (has_label && *p == '=') {
        p++;
        define_equ_or_set(a, label_buf, false, p, loc);
        return true;
    }

    /* Read mnemonic / directive token */
    const char *mnem_start = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    size_t mnem_len = (size_t)(p - mnem_start);
    char mnem[64];
    if (mnem_len >= sizeof(mnem)) mnem_len = sizeof(mnem) - 1;
    memcpy(mnem, mnem_start, mnem_len);
    mnem[mnem_len] = '\0';

    mot_skip_ws(&p);
    const char *ops = p;

    /* Handle column-0 directives that take arguments (e.g. "ifd FOO" at col 0) */
    if (has_label && is_if_directive(label_buf)) {
        /* Shift: label_buf was actually the directive, mnem+ops is the argument */
        ops = mnem_start;
        strncpy(mnem, label_buf, sizeof(mnem) - 1);
        mnem[sizeof(mnem) - 1] = '\0';
        has_label = false;
    }

    /* Macro definition: "name macro" or "macro name" */
    if (has_label && eq_nocase(mnem, "macro")) {
        MacroDef *m = (MacroDef *)calloc(1, sizeof(MacroDef));
        m->name = strpool_intern_lower(&a->strpool, label_buf);
        m->next = ms->macros;
        ms->macros = m;
        ms->recording_macro = m;
        return true;
    }
    if (!has_label && eq_nocase(mnem, "macro")) {
        char mname[128];
        size_t i = 0;
        const char *mp = ops;
        while (*mp && is_label_char(*mp) && i + 1 < sizeof(mname)) mname[i++] = *mp++;
        mname[i] = '\0';
        MacroDef *m = (MacroDef *)calloc(1, sizeof(MacroDef));
        m->name = strpool_intern_lower(&a->strpool, mname);
        m->next = ms->macros;
        ms->macros = m;
        ms->recording_macro = m;
        return true;
    }

    /* Split mnemonic base + optional .size suffix */
    char base[64];
    const char *dot = strchr(mnem, '.');
    const char *suffix = NULL;
    if (dot) {
        size_t blen = (size_t)(dot - mnem);
        memcpy(base, mnem, blen);
        base[blen] = '\0';
        suffix = dot + 1;
    } else {
        strcpy(base, mnem);
    }

    /* Handle equ / set / equr / reg / rs / so / fo before defining a label atom */
    if (has_label && eq_nocase(mnem, "equ")) {
        define_equ_or_set(a, label_buf, false, ops, loc);
        return true;
    }
    if (has_label && (eq_nocase(mnem, "equr") || eq_nocase(mnem, "reg"))) {
        define_reg_alias(ms, label_buf, ops);
        return true;
    }
    if (has_label && eq_nocase(mnem, "set")) {
        define_equ_or_set(a, label_buf, true, ops, loc);
        return true;
    }
    if (eq_nocase(base, "rs") || eq_nocase(base, "so") || eq_nocase(base, "fo")) {
        uint8_t w = parse_size_width(suffix, 2);
        if (!w) { diag_error(&a->diag, loc, "invalid size '.%s' for %s", suffix, base); return false; }
        int64_t cnt = 1;
        if (*ops != '\0') {
            const char *cp = ops;
            Expr *ce = mot_parse_expr(a, &cp, loc);
            ExprVal cv;
            if (!ce || !expr_eval(ce, a->current_section, 0, &cv) || cv.kind != VAL_CONST) {
                diag_error(&a->diag, loc, "%s count must be constant", base);
                return false;
            }
            cnt = cv.val;
        }
        if (eq_nocase(base, "fo")) {
            ms->fo_counter -= cnt * w;
            if (has_label) {
                Symbol *sym = symtab_get_or_create(&a->symtab, label_buf);
                sym->kind = SYM_EQU; sym->flags |= SYM_FLAG_DEFINED;
                sym->value = ms->fo_counter; sym->def_loc = loc;
            }
            update_fo_sym(ms);
        } else if (eq_nocase(base, "so")) {
            if (has_label) {
                Symbol *sym = symtab_get_or_create(&a->symtab, label_buf);
                sym->kind = SYM_EQU; sym->flags |= SYM_FLAG_DEFINED;
                sym->value = ms->so_counter; sym->def_loc = loc;
            }
            ms->so_counter += cnt * w;
            update_so_sym(ms);
        } else {
            if (has_label) {
                Symbol *sym = symtab_get_or_create(&a->symtab, label_buf);
                sym->kind = SYM_EQU; sym->flags |= SYM_FLAG_DEFINED;
                sym->value = ms->rs_counter; sym->def_loc = loc;
            }
            ms->rs_counter += cnt * w;
            update_rs_sym(ms);
        }
        return true;
    }

    if (has_label) {
        define_label(a, label_buf, loc);
    }

    /* Conditionals */
    if (is_if_directive(base)) {
        if (ms->cond_depth >= MOT_MAX_COND_DEPTH) {
            diag_error(&a->diag, loc, "conditional nesting too deep");
            return false;
        }
        bool res = false;
        eval_cond(ms, base, ops, loc, &res);
        CondFrame *cf = &ms->cond_stack[ms->cond_depth++];
        cf->parent_active = true;
        cf->this_active = res;
        cf->any_taken = res;
        cf->seen_else = false;
        return true;
    }
    if (eq_nocase(base, "else")) {
        if (ms->cond_depth == 0) { diag_error(&a->diag, loc, "'else' without matching 'if'"); return false; }
        CondFrame *cf = &ms->cond_stack[ms->cond_depth - 1];
        cf->seen_else = true;
        cf->this_active = false;
        return true;
    }
    if (eq_nocase(base, "endc") || eq_nocase(base, "endif")) {
        if (ms->cond_depth == 0) { diag_error(&a->diag, loc, "'endc' without matching 'if'"); return false; }
        ms->cond_depth--;
        return true;
    }

    /* Preprocessor / control directives */
    if (eq_nocase(base, "include")) { return handle_include(ms, ops, loc); }
    if (eq_nocase(base, "incbin"))  { return handle_incbin(ms, ops, loc); }
    if (eq_nocase(base, "incdir")) {
        const char *ip = ops;
        char dir[512];
        extract_filename_arg(&ip, dir, sizeof(dir));
        if (dir[0] && a->opts.include_dir_count < CHASM_MAX_INCLUDES) {
            a->opts.include_dirs[a->opts.include_dir_count++] = strpool_intern(&a->strpool, dir);
        }
        return true;
    }
    if (eq_nocase(base, "mexit"))   { *stop_macro = true; return true; }
    if (eq_nocase(base, "end"))     { *stop_file = true; return true; }
    if (eq_nocase(base, "rsreset")) { ms->rs_counter = 0; update_rs_sym(ms); return true; }
    if (eq_nocase(base, "rseven"))  { if (ms->rs_counter & 1) ms->rs_counter++; update_rs_sym(ms); return true; }
    if (eq_nocase(base, "clrso"))   { ms->so_counter = 0; update_so_sym(ms); return true; }
    if (eq_nocase(base, "clrfo"))   { ms->fo_counter = 0; update_fo_sym(ms); return true; }
    if (eq_nocase(base, "rsset") || eq_nocase(base, "setso") || eq_nocase(base, "setfo")) {
        const char *cp = ops;
        Expr *ce = mot_parse_expr(a, &cp, loc);
        ExprVal cv;
        if (!ce || !expr_eval(ce, a->current_section, 0, &cv) || cv.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "%s requires constant expression", base);
            return false;
        }
        if (eq_nocase(base, "setso")) { ms->so_counter = cv.val; update_so_sym(ms); }
        else if (eq_nocase(base, "setfo")) { ms->fo_counter = cv.val; update_fo_sym(ms); }
        else { ms->rs_counter = cv.val; update_rs_sym(ms); }
        return true;
    }
    if (eq_nocase(base, "rept")) {
        const char *cp = ops;
        Expr *ce = mot_parse_expr(a, &cp, loc);
        ExprVal cv;
        if (!ce || !expr_eval(ce, a->current_section, 0, &cv) || cv.kind != VAL_CONST || cv.val < 0) {
            diag_error(&a->diag, loc, "rept requires non-negative constant count");
            return false;
        }
        ms->recording_rept = true;
        ms->rept_count = cv.val;
        ms->rept_nesting = 0;
        return true;
    }
    if (eq_nocase(base, "fail")) {
        diag_error(&a->diag, loc, "fail: %s", ops);
        return false;
    }
    if (eq_nocase(base, "printt") || eq_nocase(base, "echo")) {
        if (!a->diag.quiet) printf("%s\n", ops);
        return true;
    }
    if (eq_nocase(base, "printv")) {
        const char *cp = ops;
        Expr *ce = mot_parse_expr(a, &cp, loc);
        ExprVal cv;
        if (ce && expr_eval(ce, a->current_section, 0, &cv) && cv.kind == VAL_CONST && !a->diag.quiet) {
            printf("$%llX (%lld)\n", (unsigned long long)cv.val, (long long)cv.val);
        }
        return true;
    }
    if (eq_nocase(base, "mc68000")) { a->opts.cpu_model = "68000"; return true; }
    if (eq_nocase(base, "mc68010")) { a->opts.cpu_model = "68010"; return true; }
    if (eq_nocase(base, "mc68020")) { a->opts.cpu_model = "68020"; return true; }
    if (eq_nocase(base, "mc68030")) { a->opts.cpu_model = "68030"; return true; }
    if (eq_nocase(base, "mc68040")) { a->opts.cpu_model = "68040"; return true; }
    if (eq_nocase(base, "mc68060")) { a->opts.cpu_model = "68060"; return true; }
    if (eq_nocase(base, "opt")) {
        if (strstr(ops, "o+") || strstr(ops, "O+")) a->opts.no_opt = false;
        if (strstr(ops, "o-") || strstr(ops, "O-")) a->opts.no_opt = true;
        return true;
    }
    if (eq_nocase(base, "machine") || eq_nocase(base, "cpu") ||
        eq_nocase(base, "fpu") || eq_nocase(base, "mmu") || eq_nocase(base, "list") ||
        eq_nocase(base, "nolist") || eq_nocase(base, "plist") || eq_nocase(base, "plen") ||
        eq_nocase(base, "llen") || eq_nocase(base, "spc") || eq_nocase(base, "page") ||
        eq_nocase(base, "ttl") || eq_nocase(base, "subttl") || eq_nocase(base, "idnt") ||
        eq_nocase(base, "comment") || eq_nocase(base, "output") || eq_nocase(base, "auto") ||
        eq_nocase(base, "jumptable") || eq_nocase(base, "inform")) {
        return true;
    }

    /* Data & section directives */
    if (eq_nocase(base, "dc")) {
        if (suffix && eq_nocase(suffix, "s")) return handle_dc_float(a, false, ops, loc);
        if (suffix && eq_nocase(suffix, "d")) return handle_dc_float(a, true, ops, loc);
        uint8_t w = parse_size_width(suffix, 2);
        if (!w || w > 4) { diag_error(&a->diag, loc, "invalid size '.%s' for dc", suffix); return false; }
        return handle_dc(a, w, ops, loc);
    }
    if (eq_nocase(base, "ds") || eq_nocase(base, "dx")) {
        uint8_t w = parse_size_width(suffix, 2);
        if (!w || w > 4) { diag_error(&a->diag, loc, "invalid size '.%s' for %s", suffix, base); return false; }
        return handle_ds_or_dcb(a, w, false, ops, loc);
    }
    if (eq_nocase(base, "dcb") || eq_nocase(base, "blk")) {
        uint8_t w = parse_size_width(suffix, 2);
        if (!w || w > 4) { diag_error(&a->diag, loc, "invalid size '.%s' for %s", suffix, base); return false; }
        return handle_ds_or_dcb(a, w, true, ops, loc);
    }
    if (eq_nocase(base, "even")) {
        Section *sec = asm_ensure_section(a);
        Atom *at = asm_add_atom(a, sec, ATOM_ALIGN, loc);
        at->u.align.align = 2;
        at->u.align.offset = 0;
        at->u.align.fill = 0;
        return true;
    }
    if (eq_nocase(base, "odd")) {
        Section *sec = asm_ensure_section(a);
        Atom *at = asm_add_atom(a, sec, ATOM_ALIGN, loc);
        at->u.align.align = 2;
        at->u.align.offset = 1;
        at->u.align.fill = 0;
        return true;
    }
    if (eq_nocase(base, "cnop")) {
        const char *cp = ops;
        Expr *off_e = mot_parse_expr(a, &cp, loc);
        if (!off_e) return false;
        mot_skip_ws(&cp);
        if (*cp != ',') { diag_error(&a->diag, loc, "expected ',' in cnop"); return false; }
        cp++;
        Expr *aln_e = mot_parse_expr(a, &cp, loc);
        if (!aln_e) return false;
        ExprVal ov, av;
        if (!expr_eval(off_e, a->current_section, 0, &ov) || ov.kind != VAL_CONST ||
            !expr_eval(aln_e, a->current_section, 0, &av) || av.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "cnop arguments must be constants");
            return false;
        }
        Section *sec = asm_ensure_section(a);
        Atom *at = asm_add_atom(a, sec, ATOM_ALIGN, loc);
        at->u.align.offset = (uint32_t)ov.val;
        at->u.align.align = (uint32_t)av.val;
        at->u.align.fill = (sec->type == SEC_CODE) ? 0x4E71 : 0;
        return true;
    }
    if (eq_nocase(base, "align")) {
        const char *cp = ops;
        Expr *aln_e = mot_parse_expr(a, &cp, loc);
        if (!aln_e) return false;
        ExprVal av;
        if (!expr_eval(aln_e, a->current_section, 0, &av) || av.kind != VAL_CONST || av.val < 0 || av.val > 16) {
            diag_error(&a->diag, loc, "align argument must be constant power-of-2 exponent");
            return false;
        }
        Section *sec = asm_ensure_section(a);
        Atom *at = asm_add_atom(a, sec, ATOM_ALIGN, loc);
        at->u.align.align = 1u << (uint32_t)av.val;
        at->u.align.offset = 0;
        at->u.align.fill = 0;
        return true;
    }
    if (eq_nocase(base, "section")) { return handle_section(a, ops, loc); }
    if (eq_nocase(base, "code"))   { asm_get_or_create_section(a, "CODE", SEC_CODE, MEM_ANY); return true; }
    if (eq_nocase(base, "code_c")) { asm_get_or_create_section(a, "CODE", SEC_CODE, MEM_CHIP); return true; }
    if (eq_nocase(base, "code_f")) { asm_get_or_create_section(a, "CODE", SEC_CODE, MEM_FAST); return true; }
    if (eq_nocase(base, "data"))   { asm_get_or_create_section(a, "DATA", SEC_DATA, MEM_ANY); return true; }
    if (eq_nocase(base, "data_c")) { asm_get_or_create_section(a, "DATA", SEC_DATA, MEM_CHIP); return true; }
    if (eq_nocase(base, "data_f")) { asm_get_or_create_section(a, "DATA", SEC_DATA, MEM_FAST); return true; }
    if (eq_nocase(base, "bss"))    { asm_get_or_create_section(a, "BSS",  SEC_BSS,  MEM_ANY); return true; }
    if (eq_nocase(base, "bss_c"))  { asm_get_or_create_section(a, "BSS",  SEC_BSS,  MEM_CHIP); return true; }
    if (eq_nocase(base, "bss_f"))  { asm_get_or_create_section(a, "BSS",  SEC_BSS,  MEM_FAST); return true; }
    if (eq_nocase(base, "xdef") || eq_nocase(base, "public") || eq_nocase(base, "global")) { return handle_sym_list(a, ops, true, loc); }
    if (eq_nocase(base, "xref")) { return handle_sym_list(a, ops, false, loc); }

    /* Check for macro invocation */
    MacroDef *mac = find_macro(ms, base);
    if (mac) {
        return invoke_macro(ms, mac, suffix, ops, loc);
    }

    /* Emit line debug marker if requested */
    if (a->opts.line_debug) {
        Section *sec = asm_ensure_section(a);
        Atom *la = asm_add_atom(a, sec, ATOM_LINE, loc);
        la->u.line_info.file = loc.file;
        la->u.line_info.line = loc.line;
    }

    /* Delegate to CPU backend (expanding equr / reg aliases in operands) */
    if (a->cpu && a->cpu->parse_inst) {
        char sub_ops[4096];
        substitute_reg_aliases(ms, ops, sub_ops, sizeof(sub_ops));
        return a->cpu->parse_inst(a, loc, mnem, sub_ops);
    }

    diag_error(&a->diag, loc, "unknown directive or mnemonic '%s'", mnem);
    return false;
}

static bool parse_buffer_internal(MotState *ms, const char *filename, const char *src, size_t len) {
    const char *interned_file = strpool_intern(&ms->a->strpool, filename ? filename : "<buffer>");
    uint32_t line_no = 1;
    size_t pos = 0;
    char line_buf[4096];
    bool stop_file = false;
    bool stop_macro = false;

    while (pos < len && !stop_file) {
        size_t start = pos;
        while (pos < len && src[pos] != '\n') pos++;
        size_t l = pos - start;
        if (pos < len && src[pos] == '\n') pos++;

        if (l >= sizeof(line_buf)) l = sizeof(line_buf) - 1;
        memcpy(line_buf, src + start, l);
        line_buf[l] = '\0';

        SourceLoc loc = { interned_file, line_no, 0 };
        parse_line_internal(ms, line_buf, loc, &stop_file, &stop_macro);
        line_no++;
    }

    return ms->a->diag.error_count == 0;
}

static bool mot_parse_buffer(Assembly *a, const char *filename, const char *src, size_t len) {
    MotState ms;
    memset(&ms, 0, sizeof(ms));
    ms.a = a;
    bool ok = parse_buffer_internal(&ms, filename, src, len);
    free_macros(&ms);
    return ok;
}

static bool mot_parse_file(Assembly *a, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        SourceLoc loc = { filename, 0, 0 };
        diag_error(&a->diag, loc, "cannot open input file '%s'", filename);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
        return false;
    }

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        fprintf(stderr, "chasm: fatal: out of memory\n");
        exit(1);
    }
    size_t nread = fread(buf, 1, (size_t)sz, f);
    buf[nread] = '\0';
    fclose(f);

    bool ok = mot_parse_buffer(a, filename, buf, nread);
    free(buf);
    return ok;
}

const SyntaxBackend syntax_mot_backend = {
    .name = "mot",
    .parse_file = mot_parse_file,
    .parse_buffer = mot_parse_buffer
};
