#include "m68k_isa.h"
#include "../../syntax/mot/mot_expr.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void m68k_put_be16(uint8_t *dst, uint16_t val) {
    if (!dst) return;
    dst[0] = (uint8_t)((val >> 8) & 0xFF);
    dst[1] = (uint8_t)(val & 0xFF);
}

void m68k_put_be32(uint8_t *dst, uint32_t val) {
    if (!dst) return;
    dst[0] = (uint8_t)((val >> 24) & 0xFF);
    dst[1] = (uint8_t)((val >> 16) & 0xFF);
    dst[2] = (uint8_t)((val >> 8) & 0xFF);
    dst[3] = (uint8_t)(val & 0xFF);
}

static bool match_reg_d(const char *s, size_t len, uint8_t *reg_out) {
    if (len == 2 && (s[0] == 'd' || s[0] == 'D') && s[1] >= '0' && s[1] <= '7') {
        *reg_out = (uint8_t)(s[1] - '0');
        return true;
    }
    return false;
}

static bool match_reg_a(const char *s, size_t len, uint8_t *reg_out) {
    if (len == 2 && (s[0] == 'a' || s[0] == 'A') && s[1] >= '0' && s[1] <= '7') {
        *reg_out = (uint8_t)(s[1] - '0');
        return true;
    }
    if (len == 2 && (s[0] == 's' || s[0] == 'S') && (s[1] == 'p' || s[1] == 'P')) {
        *reg_out = 7;
        return true;
    }
    return false;
}

static bool match_reg_za(const char *s, size_t len, uint8_t *reg_out) {
    if (len == 3 && (s[0] == 'z' || s[0] == 'Z')) {
        return match_reg_a(s + 1, 2, reg_out);
    }
    return false;
}

static bool match_pc(const char *s, size_t len) {
    return len == 2 && (s[0] == 'p' || s[0] == 'P') && (s[1] == 'c' || s[1] == 'C');
}

static bool match_zpc(const char *s, size_t len) {
    return len == 3 && (s[0] == 'z' || s[0] == 'Z') &&
           (s[1] == 'p' || s[1] == 'P') && (s[2] == 'c' || s[2] == 'C');
}

static bool match_word_nocase(const char *s, size_t len, const char *kw) {
    if (strlen(kw) != len) return false;
    for (size_t i = 0; i < len; ++i) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)kw[i])) return false;
    }
    return true;
}

static bool match_reg_fp(const char *s, size_t len, uint8_t *reg_out) {
    if (len == 3 && (s[0] == 'f' || s[0] == 'F') && (s[1] == 'p' || s[1] == 'P') &&
        s[2] >= '0' && s[2] <= '7') {
        *reg_out = (uint8_t)(s[2] - '0');
        return true;
    }
    return false;
}

static bool try_parse_fpreglist(const char *s, uint16_t *mask_out) {
    const char *p = s;
    uint16_t mask = 0;
    int count = 0;
    for (;;) {
        mot_skip_ws(&p);
        uint8_t r1 = 0;
        if (!match_reg_fp(p, 3, &r1) || (isalnum((unsigned char)p[3]) || p[3] == '_')) return false;
        p += 3;
        mot_skip_ws(&p);
        if (*p == '-') {
            p++;
            mot_skip_ws(&p);
            uint8_t r2 = 0;
            if (!match_reg_fp(p, 3, &r2) || (isalnum((unsigned char)p[3]) || p[3] == '_')) return false;
            p += 3;
            if (r2 < r1) { uint8_t t = r1; r1 = r2; r2 = t; }
            for (uint8_t r = r1; r <= r2; ++r) mask |= (uint16_t)(1u << r);
            count += 2;
        } else {
            mask |= (uint16_t)(1u << r1);
            count++;
        }
        mot_skip_ws(&p);
        if (*p == '/') p++;
        else if (*p == '\0') break;
        else return false;
    }
    if (count == 0) return false;
    *mask_out = mask;
    return true;
}

static bool try_parse_fpctrl_list(const char *s, uint8_t *mask_out) {
    const char *p = s;
    uint8_t mask = 0;
    int count = 0;
    for (;;) {
        mot_skip_ws(&p);
        const char *st = p;
        while (*p && isalnum((unsigned char)*p)) p++;
        size_t l = (size_t)(p - st);
        if (match_word_nocase(st, l, "fpcr"))       mask |= 4;
        else if (match_word_nocase(st, l, "fpsr"))  mask |= 2;
        else if (match_word_nocase(st, l, "fpiar")) mask |= 1;
        else return false;
        count++;
        mot_skip_ws(&p);
        if (*p == '/') p++;
        else if (*p == '\0') break;
        else return false;
    }
    if (count == 0) return false;
    *mask_out = mask;
    return true;
}

static void encode_ieee_single(double v, uint8_t out[4]) {
    float f = (float)v;
    uint32_t bits = 0;
    memcpy(&bits, &f, 4);
    m68k_put_be32(out, bits);
}

static void encode_ieee_double(double v, uint8_t out[8]) {
    uint64_t bits = 0;
    memcpy(&bits, &v, 8);
    m68k_put_be32(out, (uint32_t)(bits >> 32));
    m68k_put_be32(out + 4, (uint32_t)(bits & 0xFFFFFFFFu));
}

static void encode_m68k_extended(double v, uint8_t out[12]) {
    uint64_t bits = 0;
    memcpy(&bits, &v, 8);
    uint32_t sign = (uint32_t)(bits >> 63);
    int32_t exp64 = (int32_t)((bits >> 52) & 0x7FFu);
    uint64_t frac52 = bits & 0x000FFFFFFFFFFFFFULL;

    uint16_t exp15 = 0;
    uint64_t mant64 = 0;
    if (exp64 == 0) {
        if (frac52 != 0) {
            /* Subnormal double -> normalized extended */
            int shift = 0;
            while ((frac52 & (1ULL << 51)) == 0) { frac52 <<= 1; shift++; }
            exp15 = (uint16_t)(16383 - 1023 - shift);
            mant64 = (1ULL << 63) | ((frac52 & 0x0007FFFFFFFFFFFFULL) << 12);
        }
    } else if (exp64 == 0x7FF) {
        exp15 = 0x7FFF;
        mant64 = frac52 ? (0xFFFFFFFFFFFFFFFFULL) : 0;
    } else {
        exp15 = (uint16_t)(exp64 - 1023 + 16383);
        mant64 = (1ULL << 63) | (frac52 << 11);
    }

    m68k_put_be16(out, (uint16_t)((sign << 15) | exp15));
    m68k_put_be16(out + 2, 0);
    m68k_put_be32(out + 4, (uint32_t)(mant64 >> 32));
    m68k_put_be32(out + 8, (uint32_t)(mant64 & 0xFFFFFFFFu));
}

static bool match_ctrl_reg(const char *s, size_t len, uint16_t *id_out) {
    struct { const char *name; uint16_t id; } tbl[] = {
        {"sfc",  0x000}, {"dfc",  0x001}, {"cacr", 0x002},
        {"tc",   0x003}, {"itt0", 0x004}, {"itt1", 0x005},
        {"dtt0", 0x006}, {"dtt1", 0x007}, {"buscr",0x008},
        {"usp",  0x800}, {"vbr",  0x801}, {"caar", 0x802},
        {"msp",  0x803}, {"isp",  0x804}, {"mmusr",0x805},
        {"urp",  0x806}, {"srp",  0x807}, {"pcr",  0x808}
    };
    for (size_t i = 0; i < sizeof(tbl) / sizeof(tbl[0]); ++i) {
        if (match_word_nocase(s, len, tbl[i].name)) {
            *id_out = tbl[i].id;
            return true;
        }
    }
    return false;
}

static bool parse_single_reg_idx(const char **p, int *idx_out) {
    mot_skip_ws(p);
    const char *s = *p;
    if ((s[0] == 'd' || s[0] == 'D') && s[1] >= '0' && s[1] <= '7' && !isalnum((unsigned char)s[2]) && s[2] != '_') {
        *idx_out = s[1] - '0';
        *p += 2;
        return true;
    }
    if ((s[0] == 'a' || s[0] == 'A') && s[1] >= '0' && s[1] <= '7' && !isalnum((unsigned char)s[2]) && s[2] != '_') {
        *idx_out = 8 + (s[1] - '0');
        *p += 2;
        return true;
    }
    if ((s[0] == 's' || s[0] == 'S') && (s[1] == 'p' || s[1] == 'P') && !isalnum((unsigned char)s[2]) && s[2] != '_') {
        *idx_out = 15;
        *p += 2;
        return true;
    }
    return false;
}

static bool try_parse_reglist(const char *s, uint16_t *mask_out) {
    const char *p = s;
    uint16_t mask = 0;
    int count = 0;
    for (;;) {
        int r1 = -1;
        if (!parse_single_reg_idx(&p, &r1)) return false;
        mot_skip_ws(&p);
        if (*p == '-') {
            p++;
            int r2 = -1;
            if (!parse_single_reg_idx(&p, &r2)) return false;
            if (r2 < r1) { int t = r1; r1 = r2; r2 = t; }
            for (int r = r1; r <= r2; ++r) mask |= (uint16_t)(1u << r);
            count += 2;
        } else {
            mask |= (uint16_t)(1u << r1);
            count++;
        }
        mot_skip_ws(&p);
        if (*p == '/') {
            p++;
        } else if (*p == '\0') {
            break;
        } else {
            return false;
        }
    }
    if (count == 0) return false;
    *mask_out = mask;
    return true;
}

/* Parse index register specification: Xn[.w|.l][*1|*2|*4|*8] */
static bool parse_index_spec(const char **p, uint8_t *reg_out, bool *is_addr_out,
                             bool *is_long_out, uint8_t *scale_out) {
    mot_skip_ws(p);
    int ridx = -1;
    if (!parse_single_reg_idx(p, &ridx)) return false;
    *is_addr_out = (ridx >= 8);
    *reg_out = (uint8_t)(ridx & 7);
    *is_long_out = false; /* Default is .w */
    *scale_out = 0;       /* Default is *1 */

    mot_skip_ws(p);
    if (**p == '.') {
        (*p)++;
        if (**p == 'l' || **p == 'L') {
            *is_long_out = true;
            (*p)++;
        } else if (**p == 'w' || **p == 'W') {
            *is_long_out = false;
            (*p)++;
        } else {
            return false;
        }
    }

    mot_skip_ws(p);
    if (**p == '*') {
        (*p)++;
        if (**p == '1') { *scale_out = 0; (*p)++; }
        else if (**p == '2') { *scale_out = 1; (*p)++; }
        else if (**p == '4') { *scale_out = 2; (*p)++; }
        else if (**p == '8') { *scale_out = 3; (*p)++; }
        else return false;
    }
    mot_skip_ws(p);
    return **p == '\0';
}

/* Parse an expression with optional .w / .l suffix */
static Expr *parse_disp_with_size(Assembly *a, const char *s, size_t len, SourceLoc loc, uint8_t *sz_out) {
    char buf[256];
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, s, len);
    buf[len] = '\0';
    *sz_out = 0; /* auto */
    if (len >= 2 && buf[len - 2] == '.') {
        if (buf[len - 1] == 'w' || buf[len - 1] == 'W') { *sz_out = 2; buf[len - 2] = '\0'; }
        else if (buf[len - 1] == 'l' || buf[len - 1] == 'L') { *sz_out = 3; buf[len - 2] = '\0'; }
    }
    const char *p = buf;
    Expr *e = mot_parse_expr(a, &p, loc);
    if (!e) return NULL;
    mot_skip_ws(&p);
    if (*p != '\0') return NULL;
    return e;
}

static int split_top_commas(const char *s, const char *parts[4], size_t lens[4]) {
    int n = 0;
    int depth_p = 0, depth_b = 0;
    const char *start = s;
    for (const char *p = s; *p; ++p) {
        if (*p == '(') depth_p++;
        else if (*p == ')') depth_p--;
        else if (*p == '[') depth_b++;
        else if (*p == ']') depth_b--;
        else if (*p == ',' && depth_p == 0 && depth_b == 0) {
            if (n < 4) { parts[n] = start; lens[n] = (size_t)(p - start); n++; }
            start = p + 1;
        }
    }
    if (n < 4) { parts[n] = start; lens[n] = strlen(start); n++; }
    for (int i = 0; i < n; ++i) {
        while (lens[i] > 0 && (*parts[i] == ' ' || *parts[i] == '\t')) { parts[i]++; lens[i]--; }
        while (lens[i] > 0 && (parts[i][lens[i] - 1] == ' ' || parts[i][lens[i] - 1] == '\t')) { lens[i]--; }
    }
    return n;
}

/* Parse 68020 memory indirect EA: ([...], ...) */
static bool parse_mem_indirect_ea(Assembly *a, const char *inside, SourceLoc loc, M68kOperand *out) {
    /* inside starts with '[' */
    const char *close_b = strchr(inside, ']');
    if (!close_b) return false;

    char inner[256];
    size_t ilen = (size_t)(close_b - (inside + 1));
    if (ilen >= sizeof(inner)) return false;
    memcpy(inner, inside + 1, ilen);
    inner[ilen] = '\0';

    const char *iparts[4];
    size_t ilens[4];
    int nin = split_top_commas(inner, iparts, ilens);

    bool has_base = false, is_pc = false, base_sup = false;
    uint8_t base_reg = 0;
    bool has_idx = false;
    Expr *bd = NULL;
    uint8_t bd_sz = 1; /* null by default */

    for (int i = 0; i < nin; ++i) {
        if (ilens[i] == 0) continue;
        uint8_t r = 0;
        if (!has_base && match_reg_a(iparts[i], ilens[i], &r)) {
            has_base = true; base_reg = r;
        } else if (!has_base && match_reg_za(iparts[i], ilens[i], &r)) {
            has_base = true; base_reg = r; base_sup = true;
        } else if (!has_base && match_pc(iparts[i], ilens[i])) {
            has_base = true; is_pc = true;
        } else if (!has_base && match_zpc(iparts[i], ilens[i])) {
            has_base = true; is_pc = true; base_sup = true;
        } else if (!has_idx) {
            char ibuf[64];
            size_t l = ilens[i] < sizeof(ibuf) - 1 ? ilens[i] : sizeof(ibuf) - 1;
            memcpy(ibuf, iparts[i], l); ibuf[l] = '\0';
            const char *ip = ibuf;
            if (parse_index_spec(&ip, &out->idx_reg, &out->idx_is_addr, &out->idx_long, &out->idx_scale)) {
                has_idx = true;
                continue;
            }
            if (!bd) {
                bd = parse_disp_with_size(a, iparts[i], ilens[i], loc, &bd_sz);
                if (!bd) return false;
                if (bd_sz == 0) bd_sz = 0; /* auto */
            } else {
                return false;
            }
        } else {
            return false;
        }
    }

    if (!has_base) {
        base_sup = true;
    }

    /* Parse optional parts after ']' : ,Xn ,od */
    const char *after = close_b + 1;
    mot_skip_ws(&after);
    bool post_idx = false;
    Expr *od = NULL;
    uint8_t od_sz = 1; /* null */

    if (*after == ',') {
        after++;
        const char *aparts[4];
        size_t alens[4];
        int na = split_top_commas(after, aparts, alens);
        for (int i = 0; i < na; ++i) {
            if (alens[i] == 0) continue;
            if (!has_idx) {
                char ibuf[64];
                size_t l = alens[i] < sizeof(ibuf) - 1 ? alens[i] : sizeof(ibuf) - 1;
                memcpy(ibuf, aparts[i], l); ibuf[l] = '\0';
                const char *ip = ibuf;
                if (parse_index_spec(&ip, &out->idx_reg, &out->idx_is_addr, &out->idx_long, &out->idx_scale)) {
                    has_idx = true;
                    post_idx = true;
                    continue;
                }
            }
            if (!od) {
                od = parse_disp_with_size(a, aparts[i], alens[i], loc, &od_sz);
                if (!od) return false;
            } else {
                return false;
            }
        }
    } else if (*after != '\0') {
        return false;
    }

    out->kind = is_pc ? EA_PC_INDEX : EA_INDEX;
    out->reg = base_reg;
    out->expr = bd;
    out->bd_size = bd ? bd_sz : 1;
    out->full_ext = true;
    out->base_suppress = base_sup;
    out->idx_suppress = !has_idx;
    out->mem_indirect = true;
    out->post_indexed = post_idx;
    out->outer_disp = od;
    out->od_size = od ? od_sz : 1;
    return true;
}

/* Parse the parenthesized part of indirect / disp / index EA */
static bool parse_paren_ea(Assembly *a, const char *inside, Expr *outer_disp,
                           bool is_postinc, bool is_predec, SourceLoc loc, M68kOperand *out) {
    const char *trim = inside;
    mot_skip_ws(&trim);
    if (*trim == '[' && !outer_disp && !is_postinc && !is_predec) {
        return parse_mem_indirect_ea(a, trim, loc, out);
    }

    const char *parts[4] = {0};
    size_t lens[4] = {0};
    int nparts = split_top_commas(inside, parts, lens);

    uint8_t base_reg = 0;

    /* Case 1: 1 part -> (An), (An)+, -(An), d16(An), d16(pc), (ZAn), (ZPC), (Xn) */
    if (nparts == 1) {
        if (match_reg_a(parts[0], lens[0], &base_reg)) {
            out->reg = base_reg;
            if (outer_disp) {
                out->kind = EA_DISP16;
                out->expr = outer_disp;
            } else if (is_postinc) {
                out->kind = EA_POSTINC;
            } else if (is_predec) {
                out->kind = EA_PREDEC;
            } else {
                out->kind = EA_IND;
            }
            return true;
        }
        if (match_pc(parts[0], lens[0])) {
            out->kind = EA_PC_DISP16;
            out->expr = outer_disp ? outer_disp : expr_make_int(&a->arena, 0);
            return true;
        }
        if (match_reg_za(parts[0], lens[0], &base_reg) || match_zpc(parts[0], lens[0])) {
            bool is_pc = match_zpc(parts[0], lens[0]);
            out->kind = is_pc ? EA_PC_INDEX : EA_INDEX;
            out->reg = base_reg;
            out->expr = outer_disp;
            out->bd_size = outer_disp ? 0 : 1;
            out->full_ext = true;
            out->base_suppress = true;
            out->idx_suppress = true;
            return true;
        }
        return false;
    }

    /* Case 2: 2 parts -> (d,An), (d,pc), d8(An,Xn), d8(pc,Xn), (An,Xn), (pc,Xn), (ZAn,Xn), (bd,Xn) */
    if (nparts == 2) {
        bool is_pc = match_pc(parts[0], lens[0]) || match_zpc(parts[0], lens[0]);
        bool base_sup = match_reg_za(parts[0], lens[0], &base_reg) || match_zpc(parts[0], lens[0]);
        if (match_reg_a(parts[0], lens[0], &base_reg) || base_sup || is_pc) {
            char idx_buf[64];
            size_t ilen = lens[1] < sizeof(idx_buf) - 1 ? lens[1] : sizeof(idx_buf) - 1;
            memcpy(idx_buf, parts[1], ilen);
            idx_buf[ilen] = '\0';
            const char *ip = idx_buf;
            if (!parse_index_spec(&ip, &out->idx_reg, &out->idx_is_addr, &out->idx_long, &out->idx_scale)) {
                diag_error(&a->diag, loc, "invalid index register '%s'", idx_buf);
                return false;
            }
            out->kind = is_pc ? EA_PC_INDEX : EA_INDEX;
            out->reg = base_reg;
            out->expr = outer_disp ? outer_disp : (base_sup ? NULL : expr_make_int(&a->arena, 0));
            if (base_sup) {
                out->full_ext = true;
                out->base_suppress = true;
                out->bd_size = outer_disp ? 0 : 1;
            }
            return true;
        }

        /* (disp,An) / (disp,pc) / (disp,ZAn) / (disp,ZPC) */
        bool is_pc1 = match_pc(parts[1], lens[1]) || match_zpc(parts[1], lens[1]);
        bool base_sup1 = match_reg_za(parts[1], lens[1], &base_reg) || match_zpc(parts[1], lens[1]);
        if (match_reg_a(parts[1], lens[1], &base_reg) || base_sup1 || is_pc1) {
            uint8_t bd_sz = 0;
            Expr *disp = parse_disp_with_size(a, parts[0], lens[0], loc, &bd_sz);
            if (!disp) return false;
            if (base_sup1 || bd_sz == 3) {
                out->kind = is_pc1 ? EA_PC_INDEX : EA_INDEX;
                out->reg = base_reg;
                out->expr = disp;
                out->bd_size = bd_sz;
                out->full_ext = true;
                out->base_suppress = base_sup1;
                out->idx_suppress = true;
            } else {
                out->kind = is_pc1 ? EA_PC_DISP16 : EA_DISP16;
                out->reg = base_reg;
                out->expr = disp;
            }
            return true;
        }

        /* (bd,Xn.w/l*scale) — suppressed base register */
        {
            char idx_buf[64];
            size_t ilen = lens[1] < sizeof(idx_buf) - 1 ? lens[1] : sizeof(idx_buf) - 1;
            memcpy(idx_buf, parts[1], ilen);
            idx_buf[ilen] = '\0';
            const char *ip = idx_buf;
            if (parse_index_spec(&ip, &out->idx_reg, &out->idx_is_addr, &out->idx_long, &out->idx_scale)) {
                uint8_t bd_sz = 0;
                Expr *disp = parse_disp_with_size(a, parts[0], lens[0], loc, &bd_sz);
                if (!disp) return false;
                out->kind = EA_INDEX;
                out->reg = 0;
                out->expr = disp;
                out->bd_size = bd_sz;
                out->full_ext = true;
                out->base_suppress = true;
                return true;
            }
        }
        return false;
    }

    /* Case 3: 3 parts -> (disp,An,Xn) / (disp,pc,Xn) / (disp,ZAn,Xn) */
    if (nparts == 3) {
        bool is_pc = match_pc(parts[1], lens[1]) || match_zpc(parts[1], lens[1]);
        bool base_sup = match_reg_za(parts[1], lens[1], &base_reg) || match_zpc(parts[1], lens[1]);
        if (!is_pc && !base_sup && !match_reg_a(parts[1], lens[1], &base_reg)) {
            return false;
        }
        uint8_t bd_sz = 0;
        Expr *disp = parse_disp_with_size(a, parts[0], lens[0], loc, &bd_sz);
        if (!disp) return false;

        char idx_buf[64];
        size_t ilen = lens[2] < sizeof(idx_buf) - 1 ? lens[2] : sizeof(idx_buf) - 1;
        memcpy(idx_buf, parts[2], ilen);
        idx_buf[ilen] = '\0';
        const char *ip = idx_buf;
        if (!parse_index_spec(&ip, &out->idx_reg, &out->idx_is_addr, &out->idx_long, &out->idx_scale)) {
            diag_error(&a->diag, loc, "invalid index register '%s'", idx_buf);
            return false;
        }
        out->kind = is_pc ? EA_PC_INDEX : EA_INDEX;
        out->reg = base_reg;
        out->expr = disp;
        out->bd_size = bd_sz;
        if (base_sup || bd_sz == 2 || bd_sz == 3) {
            out->full_ext = true;
            out->base_suppress = base_sup;
        }
        return true;
    }

    return false;
}

static bool parse_bitfield_spec(Assembly *a, const char *s, SourceLoc loc, M68kBitfield *bf) {
    /* s points inside '{...}' (without braces) */
    const char *colon = strchr(s, ':');
    if (!colon) {
        diag_error(&a->diag, loc, "expected ':' in bitfield specifier '{offset:width}'");
        return false;
    }

    char off_buf[128], wid_buf[128];
    size_t olen = (size_t)(colon - s);
    if (olen >= sizeof(off_buf)) olen = sizeof(off_buf) - 1;
    memcpy(off_buf, s, olen); off_buf[olen] = '\0';
    strncpy(wid_buf, colon + 1, sizeof(wid_buf) - 1);
    wid_buf[sizeof(wid_buf) - 1] = '\0';

    const char *op = off_buf; mot_skip_ws(&op);
    size_t ol = strlen(op); while (ol > 0 && (op[ol-1] == ' ' || op[ol-1] == '\t')) ol--;
    uint8_t r = 0;
    if (match_reg_d(op, ol, &r)) {
        bf->off_is_reg = true;
        bf->off_reg = r;
    } else {
        if (*op == '#') op++;
        bf->off_is_reg = false;
        bf->off_expr = mot_parse_expr(a, &op, loc);
        if (!bf->off_expr) return false;
    }

    const char *wp = wid_buf; mot_skip_ws(&wp);
    size_t wl = strlen(wp); while (wl > 0 && (wp[wl-1] == ' ' || wp[wl-1] == '\t')) wl--;
    if (match_reg_d(wp, wl, &r)) {
        bf->wid_is_reg = true;
        bf->wid_reg = r;
    } else {
        if (*wp == '#') wp++;
        bf->wid_is_reg = false;
        bf->wid_expr = mot_parse_expr(a, &wp, loc);
        if (!bf->wid_expr) return false;
    }

    bf->present = true;
    return true;
}

bool m68k_parse_operand(Assembly *a, const char *text, SourceLoc loc, uint32_t parse_flags, M68kOperand *out) {
    memset(out, 0, sizeof(*out));
    const char *p = text;
    mot_skip_ws(&p);
    size_t len = strlen(p);
    while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
    if (len == 0) {
        diag_error(&a->diag, loc, "empty operand");
        return false;
    }

    char buf[512];
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, p, len);
    buf[len] = '\0';

    /* Strip trailing 68020 bitfield specifier {offset:width} if present */
    if (buf[len - 1] == '}') {
        char *lbrace = strrchr(buf, '{');
        if (lbrace) {
            buf[len - 1] = '\0';
            if (!parse_bitfield_spec(a, lbrace + 1, loc, &out->bf)) {
                return false;
            }
            *lbrace = '\0';
            len = strlen(buf);
            while (len > 0 && (buf[len - 1] == ' ' || buf[len - 1] == '\t')) buf[--len] = '\0';
        }
    }

    /* Immediate: #expr or #float */
    if (buf[0] == '#') {
        if (parse_flags & M68K_PARSE_FPIMM) {
            char *endp = NULL;
            double dv = strtod(buf + 1, &endp);
            if (endp && endp != buf + 1) {
                while (*endp == ' ' || *endp == '\t') endp++;
                if (*endp == '\0') {
                    out->kind = EA_FPIMM;
                    out->fp_imm = dv;
                    return true;
                }
            }
        }
        const char *ep = buf + 1;
        Expr *e = mot_parse_expr(a, &ep, loc);
        if (!e) return false;
        out->kind = EA_IMM;
        out->expr = e;
        return true;
    }

    /* Register pair Dn:Dm (68020 32-bit mul/div) */
    if (len == 5 && buf[2] == ':') {
        uint8_t r1 = 0, r2 = 0;
        if (match_reg_d(buf, 2, &r1) && match_reg_d(buf + 3, 2, &r2)) {
            out->kind = EA_REGPAIR;
            out->reg = r1;
            out->reg2 = r2;
            return true;
        }
    }

    /* Direct registers */
    uint8_t r = 0;
    uint16_t ctrl_id = 0;
    if (match_reg_d(buf, len, &r)) { out->kind = EA_DN; out->reg = r; return true; }
    if (match_reg_a(buf, len, &r)) { out->kind = EA_AN; out->reg = r; return true; }
    if (match_reg_fp(buf, len, &r)) { out->kind = EA_FPN; out->reg = r; return true; }
    if (match_word_nocase(buf, len, "ccr")) { out->kind = EA_CCR; return true; }
    if (match_word_nocase(buf, len, "sr"))  { out->kind = EA_SR;  return true; }
    if (match_word_nocase(buf, len, "usp")) { out->kind = EA_USP; out->ctrl_reg_id = 0x800; return true; }
    {
        uint8_t fpc_mask = 0;
        if (try_parse_fpctrl_list(buf, &fpc_mask)) {
            out->kind = EA_FPCTRL;
            out->reg = fpc_mask;
            return true;
        }
    }
    if (parse_flags & M68K_PARSE_CACHE) {
        if (match_word_nocase(buf, len, "nc")) { out->kind = EA_CACHE; out->reg = 0; return true; }
        if (match_word_nocase(buf, len, "dc")) { out->kind = EA_CACHE; out->reg = 1; return true; }
        if (match_word_nocase(buf, len, "ic")) { out->kind = EA_CACHE; out->reg = 2; return true; }
        if (match_word_nocase(buf, len, "bc")) { out->kind = EA_CACHE; out->reg = 3; return true; }
    }
    if (parse_flags & M68K_PARSE_PMMUREG) {
        /* Encode PMMU reg id in ctrl_reg_id:
           0x4000=tc, 0x4800=srp, 0x4C00=crp, 0x0800=tt0, 0x0C00=tt1, 0x6000=mmusr/psr */
        if (match_word_nocase(buf, len, "tc"))    { out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x4000; return true; }
        if (match_word_nocase(buf, len, "srp"))   { out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x4800; return true; }
        if (match_word_nocase(buf, len, "crp"))   { out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x4C00; return true; }
        if (match_word_nocase(buf, len, "tt0"))   { out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x0800; return true; }
        if (match_word_nocase(buf, len, "tt1"))   { out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x0C00; return true; }
        if (match_word_nocase(buf, len, "mmusr") || match_word_nocase(buf, len, "psr")) {
            out->kind = EA_PMMU_REG; out->ctrl_reg_id = 0x6000; return true;
        }
    }
    if (match_ctrl_reg(buf, len, &ctrl_id)) { out->kind = EA_CTRL_REG; out->ctrl_reg_id = ctrl_id; return true; }

    /* FPU register list for FMOVEM */
    if ((parse_flags & M68K_PARSE_FPREGLIST) && (strchr(buf, '-') || strchr(buf, '/'))) {
        uint16_t mask = 0;
        if (try_parse_fpreglist(buf, &mask)) {
            out->kind = EA_FPREGLIST;
            out->reglist_mask = mask;
            return true;
        }
    }

    /* Register list for MOVEM */
    if ((parse_flags & M68K_PARSE_REGLIST) && (strchr(buf, '-') || strchr(buf, '/'))) {
        uint16_t mask = 0;
        if (try_parse_reglist(buf, &mask)) {
            out->kind = EA_REGLIST;
            out->reglist_mask = mask;
            return true;
        }
    }

    /* Predecrement: -(An) */
    if (buf[0] == '-' && buf[1] == '(' && buf[len - 1] == ')') {
        char inside[256];
        size_t ilen = len - 3;
        if (ilen < sizeof(inside)) {
            memcpy(inside, buf + 2, ilen);
            inside[ilen] = '\0';
            if (parse_paren_ea(a, inside, NULL, false, true, loc, out)) {
                return true;
            }
        }
    }

    /* Postincrement: (An)+ */
    if (buf[0] == '(' && len >= 4 && buf[len - 2] == ')' && buf[len - 1] == '+') {
        char inside[256];
        size_t ilen = len - 3;
        if (ilen < sizeof(inside)) {
            memcpy(inside, buf + 1, ilen);
            inside[ilen] = '\0';
            if (parse_paren_ea(a, inside, NULL, true, false, loc, out)) {
                return true;
            }
        }
    }

    /* Indirect / disp(An) / (d,An) / (d,An,Xn) / d(pc) / ([...]) */
    if (buf[len - 1] == ')') {
        int depth = 0;
        int open_idx = -1;
        for (int i = (int)len - 1; i >= 0; --i) {
            if (buf[i] == ')') depth++;
            else if (buf[i] == '(') {
                depth--;
                if (depth == 0) { open_idx = i; break; }
            }
        }
        if (open_idx >= 0) {
            char inside[256];
            size_t ilen = (size_t)((int)len - 1 - open_idx - 1);
            if (ilen < sizeof(inside)) {
                memcpy(inside, buf + open_idx + 1, ilen);
                inside[ilen] = '\0';

                Expr *outer_disp = NULL;
                bool outer_ok = true;
                if (open_idx > 0) {
                    char prefix[256];
                    size_t plen = (size_t)open_idx;
                    if (plen >= sizeof(prefix)) plen = sizeof(prefix) - 1;
                    memcpy(prefix, buf, plen);
                    prefix[plen] = '\0';
                    const char *pp = prefix;
                    outer_disp = mot_parse_expr(a, &pp, loc);
                    if (!outer_disp) outer_ok = false;
                }

                if (outer_ok && parse_paren_ea(a, inside, outer_disp, false, false, loc, out)) {
                    return true;
                }
            }
        }
    }

    /* Absolute address: expr[.w|.l] */
    bool explicit_w = false;
    if (len >= 2 && buf[len - 2] == '.') {
        if (buf[len - 1] == 'w' || buf[len - 1] == 'W') {
            explicit_w = true;
            buf[len - 2] = '\0';
        } else if (buf[len - 1] == 'l' || buf[len - 1] == 'L') {
            buf[len - 2] = '\0';
        }
    }

    const char *ep = buf;
    Expr *e = mot_parse_expr(a, &ep, loc);
    if (!e) return false;
    mot_skip_ws(&ep);
    if (*ep != '\0') {
        diag_error(&a->diag, loc, "unexpected trailing characters '%s' in operand", ep);
        return false;
    }

    out->kind = explicit_w ? EA_ABS_W : EA_ABS_L;
    out->expr = e;
    return true;
}

uint8_t m68k_ea_bits(const M68kOperand *op) {
    switch (op->kind) {
    case EA_DN:        return (uint8_t)((0u << 3) | (op->reg & 7));
    case EA_AN:        return (uint8_t)((1u << 3) | (op->reg & 7));
    case EA_IND:       return (uint8_t)((2u << 3) | (op->reg & 7));
    case EA_POSTINC:   return (uint8_t)((3u << 3) | (op->reg & 7));
    case EA_PREDEC:    return (uint8_t)((4u << 3) | (op->reg & 7));
    case EA_DISP16:    return (uint8_t)((5u << 3) | (op->reg & 7));
    case EA_INDEX:     return (uint8_t)((6u << 3) | (op->reg & 7));
    case EA_ABS_W:     return (uint8_t)((7u << 3) | 0u);
    case EA_ABS_L:     return (uint8_t)((7u << 3) | 1u);
    case EA_PC_DISP16: return (uint8_t)((7u << 3) | 2u);
    case EA_PC_INDEX:  return (uint8_t)((7u << 3) | 3u);
    case EA_IMM:
    case EA_FPIMM:     return (uint8_t)((7u << 3) | 4u);
    default:           return 0;
    }
}

static uint8_t resolve_disp_size(const Expr *e, uint8_t hint, const Section *sec, uint32_t ext_pc, bool is_pc_rel) {
    if (!e) return 1; /* null */
    if (hint == 1 || hint == 2 || hint == 3) return hint;
    ExprVal ev;
    if (!expr_eval(e, sec, ext_pc, &ev)) return 3; /* conservative long if forward ref */
    int64_t val = ev.val;
    if (ev.kind == VAL_RELOC) {
        if (is_pc_rel && ev.sec == sec) {
            val = (ev.sym->value + ev.val) - (int64_t)ext_pc;
        } else {
            return 3; /* relocatable address requires 32-bit */
        }
    }
    if (val == 0) return 1;
    if (val >= -32768 && val <= 32767) return 2;
    return 3;
}

static bool needs_full_ext(const M68kOperand *op, const Section *sec, uint32_t ext_pc) {
    if (op->full_ext || op->base_suppress || op->idx_suppress || op->mem_indirect) return true;
    if (op->bd_size == 2 || op->bd_size == 3) return true;
    if (op->expr) {
        ExprVal ev;
        if (expr_eval(op->expr, sec, ext_pc, &ev)) {
            int64_t v = ev.val;
            if (ev.kind == VAL_RELOC) {
                if (op->kind == EA_PC_INDEX && ev.sec == sec) {
                    v = (ev.sym->value + ev.val) - (int64_t)ext_pc;
                } else {
                    return true;
                }
            }
            if (v < -128 || v > 127) return true;
        }
    }
    return false;
}

uint32_t m68k_ea_ext_size(const M68kOperand *op, M68kSize imm_size, const Section *sec, uint32_t ext_pc) {
    switch (op->kind) {
    case EA_DISP16:
    case EA_ABS_W:
    case EA_PC_DISP16:
        return 2;
    case EA_INDEX:
    case EA_PC_INDEX: {
        if (!needs_full_ext(op, sec, ext_pc)) return 2;
        uint32_t sz = 2; /* full extension word */
        uint8_t bdsz = resolve_disp_size(op->expr, op->bd_size, sec, ext_pc, op->kind == EA_PC_INDEX);
        if (bdsz == 2) sz += 2;
        else if (bdsz == 3) sz += 4;
        if (op->mem_indirect && op->outer_disp) {
            uint8_t odsz = resolve_disp_size(op->outer_disp, op->od_size, sec, ext_pc, false);
            if (odsz == 2) sz += 2;
            else if (odsz == 3) sz += 4;
        }
        return sz;
    }
    case EA_ABS_L:
        return 4;
    case EA_IMM:
        if (imm_size == M68K_SZ_DOUBLE) return 8;
        if (imm_size == M68K_SZ_EXT || imm_size == M68K_SZ_PACKED) return 12;
        if (imm_size == M68K_SZ_LONG || imm_size == M68K_SZ_SHORT) return 4;
        return 2;
    case EA_FPIMM:
        if (imm_size == M68K_SZ_DOUBLE) return 8;
        if (imm_size == M68K_SZ_EXT || imm_size == M68K_SZ_PACKED) return 12;
        return 4; /* .s single */
    default:
        return 0;
    }
}

static bool emit_full_ext(Assembly *a, Section *sec, SourceLoc loc, const M68kOperand *op,
                          uint32_t ext_pc, uint8_t *dst, uint32_t *written_out) {
    bool is_pc = (op->kind == EA_PC_INDEX);
    uint8_t bdsz = resolve_disp_size(op->expr, op->bd_size, sec, ext_pc, is_pc);
    uint8_t odsz = (op->mem_indirect && op->outer_disp)
                 ? resolve_disp_size(op->outer_disp, op->od_size, sec, ext_pc, false)
                 : 1;

    uint8_t iis = 0;
    if (op->mem_indirect) {
        if (op->idx_suppress) {
            iis = odsz; /* 1=null, 2=word, 3=long */
        } else if (op->post_indexed) {
            iis = (uint8_t)(4 + odsz); /* 5=null, 6=word, 7=long */
        } else {
            iis = odsz; /* 1=null, 2=word, 3=long (pre-indexed) */
        }
    }

    uint16_t ext = (uint16_t)(
        ((op->idx_is_addr ? 1u : 0u) << 15) |
        ((op->idx_reg & 7u) << 12) |
        ((op->idx_long ? 1u : 0u) << 11) |
        ((op->idx_scale & 3u) << 9) |
        (1u << 8) |
        ((op->base_suppress ? 1u : 0u) << 7) |
        ((op->idx_suppress ? 1u : 0u) << 6) |
        ((bdsz & 3u) << 4) |
        (iis & 7u)
    );
    m68k_put_be16(dst, ext);
    uint32_t off = 2;

    /* Base displacement */
    if (bdsz == 2 || bdsz == 3) {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined base displacement in 68020 EA");
            return false;
        }
        if (ev.kind == VAL_CONST) {
            if (bdsz == 2) { m68k_put_be16(dst ? dst + off : NULL, (uint16_t)(int16_t)ev.val); off += 2; }
            else           { m68k_put_be32(dst ? dst + off : NULL, (uint32_t)ev.val); off += 4; }
        } else if (ev.kind == VAL_RELOC) {
            if (is_pc && ev.sec == sec) {
                int64_t d = (ev.sym->value + ev.val) - (int64_t)ext_pc;
                if (bdsz == 2) { m68k_put_be16(dst ? dst + off : NULL, (uint16_t)(int16_t)d); off += 2; }
                else           { m68k_put_be32(dst ? dst + off : NULL, (uint32_t)(int32_t)d); off += 4; }
            } else if (bdsz == 3) {
                uint32_t val = (ev.sym->kind == SYM_LABEL) ? (uint32_t)(ev.sym->value + ev.val) : (uint32_t)ev.val;
                m68k_put_be32(dst ? dst + off : NULL, val);
                section_add_reloc(sec, ext_pc + off, RELOC_ABS32, ev.sym, ev.val);
                off += 4;
            } else {
                diag_error(&a->diag, loc, "relocatable base displacement requires 32-bit size");
                return false;
            }
        }
    }

    /* Outer displacement */
    if (op->mem_indirect && (odsz == 2 || odsz == 3)) {
        ExprVal ev;
        if (!expr_eval(op->outer_disp, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined outer displacement in 68020 EA");
            return false;
        }
        if (ev.kind == VAL_CONST) {
            if (odsz == 2) { m68k_put_be16(dst ? dst + off : NULL, (uint16_t)(int16_t)ev.val); off += 2; }
            else           { m68k_put_be32(dst ? dst + off : NULL, (uint32_t)ev.val); off += 4; }
        } else if (ev.kind == VAL_RELOC && odsz == 3) {
            uint32_t val = (ev.sym->kind == SYM_LABEL) ? (uint32_t)(ev.sym->value + ev.val) : (uint32_t)ev.val;
            m68k_put_be32(dst ? dst + off : NULL, val);
            section_add_reloc(sec, ext_pc + off, RELOC_ABS32, ev.sym, ev.val);
            off += 4;
        } else {
            diag_error(&a->diag, loc, "invalid outer displacement");
            return false;
        }
    }

    *written_out = off;
    return true;
}

bool m68k_emit_ea_ext(Assembly *a, Section *sec, SourceLoc loc, const M68kOperand *op,
                      M68kSize imm_size, uint32_t ext_pc, uint8_t *dst, uint32_t *written_out) {
    *written_out = 0;
    switch (op->kind) {
    case EA_DISP16: {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "displacement must be a constant expression");
            return false;
        }
        if (ev.val < -32768 || ev.val > 32767) {
            diag_error(&a->diag, loc, "16-bit displacement out of range (%lld)", (long long)ev.val);
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(int16_t)ev.val);
        *written_out = 2;
        return true;
    }

    case EA_INDEX: {
        if (needs_full_ext(op, sec, ext_pc)) {
            return emit_full_ext(a, sec, loc, op, ext_pc, dst, written_out);
        }
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "index displacement must be a constant expression");
            return false;
        }
        if (ev.val < -128 || ev.val > 127) {
            diag_error(&a->diag, loc, "8-bit index displacement out of range (%lld)", (long long)ev.val);
            return false;
        }
        uint16_t ext = (uint16_t)(
            ((op->idx_is_addr ? 1u : 0u) << 15) |
            ((op->idx_reg & 7u) << 12) |
            ((op->idx_long ? 1u : 0u) << 11) |
            ((op->idx_scale & 3u) << 9) |
            ((uint8_t)(int8_t)ev.val)
        );
        m68k_put_be16(dst, ext);
        *written_out = 2;
        return true;
    }

    case EA_PC_DISP16: {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined symbol in PC-relative operand");
            return false;
        }
        int64_t disp = 0;
        if (ev.kind == VAL_CONST) {
            disp = ev.val;
        } else if (ev.kind == VAL_RELOC && ev.sec == sec) {
            disp = (ev.sym->value + ev.val) - (int64_t)ext_pc;
        } else if (ev.kind == VAL_RELOC && ev.sym->kind == SYM_EXTERN) {
            section_add_reloc(sec, ext_pc, RELOC_PCREL16, ev.sym, ev.val);
            disp = ev.val;
        } else {
            diag_error(&a->diag, loc, "invalid PC-relative target");
            return false;
        }
        if (disp < -32768 || disp > 32767) {
            diag_error(&a->diag, loc, "PC-relative displacement out of range (%lld)", (long long)disp);
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(int16_t)disp);
        *written_out = 2;
        return true;
    }

    case EA_PC_INDEX: {
        if (needs_full_ext(op, sec, ext_pc)) {
            return emit_full_ext(a, sec, loc, op, ext_pc, dst, written_out);
        }
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined symbol in PC-index operand");
            return false;
        }
        int64_t disp = 0;
        if (ev.kind == VAL_CONST) {
            disp = ev.val;
        } else if (ev.kind == VAL_RELOC && ev.sec == sec) {
            disp = (ev.sym->value + ev.val) - (int64_t)ext_pc;
        } else {
            diag_error(&a->diag, loc, "invalid PC-index target");
            return false;
        }
        if (disp < -128 || disp > 127) {
            diag_error(&a->diag, loc, "PC-index 8-bit displacement out of range (%lld)", (long long)disp);
            return false;
        }
        uint16_t ext = (uint16_t)(
            ((op->idx_is_addr ? 1u : 0u) << 15) |
            ((op->idx_reg & 7u) << 12) |
            ((op->idx_long ? 1u : 0u) << 11) |
            ((op->idx_scale & 3u) << 9) |
            ((uint8_t)(int8_t)disp)
        );
        m68k_put_be16(dst, ext);
        *written_out = 2;
        return true;
    }

    case EA_ABS_W: {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined symbol in absolute short operand");
            return false;
        }
        if (ev.kind == VAL_CONST) {
            m68k_put_be16(dst, (uint16_t)ev.val);
        } else if (ev.kind == VAL_RELOC) {
            uint16_t val = (ev.sym->kind == SYM_LABEL) ? (uint16_t)(ev.sym->value + ev.val) : (uint16_t)ev.val;
            m68k_put_be16(dst, val);
            section_add_reloc(sec, ext_pc, RELOC_ABS16, ev.sym, ev.val);
        }
        *written_out = 2;
        return true;
    }

    case EA_ABS_L: {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined symbol in absolute long operand");
            return false;
        }
        if (ev.kind == VAL_CONST) {
            m68k_put_be32(dst, (uint32_t)ev.val);
        } else if (ev.kind == VAL_RELOC) {
            uint32_t val = (ev.sym->kind == SYM_LABEL) ? (uint32_t)(ev.sym->value + ev.val) : (uint32_t)ev.val;
            m68k_put_be32(dst, val);
            section_add_reloc(sec, ext_pc, RELOC_ABS32, ev.sym, ev.val);
        }
        *written_out = 4;
        return true;
    }

    case EA_FPIMM: {
        if (imm_size == M68K_SZ_DOUBLE) {
            if (dst) encode_ieee_double(op->fp_imm, dst);
            *written_out = 8;
        } else if (imm_size == M68K_SZ_EXT) {
            if (dst) encode_m68k_extended(op->fp_imm, dst);
            *written_out = 12;
        } else {
            if (dst) encode_ieee_single(op->fp_imm, dst);
            *written_out = 4;
        }
        return true;
    }

    case EA_IMM: {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, ext_pc, &ev)) {
            diag_error(&a->diag, loc, "undefined symbol in immediate operand");
            return false;
        }
        if (imm_size == M68K_SZ_LONG) {
            if (ev.kind == VAL_CONST) {
                m68k_put_be32(dst, (uint32_t)ev.val);
            } else if (ev.kind == VAL_RELOC) {
                uint32_t val = (ev.sym->kind == SYM_LABEL) ? (uint32_t)(ev.sym->value + ev.val) : (uint32_t)ev.val;
                m68k_put_be32(dst, val);
                section_add_reloc(sec, ext_pc, RELOC_ABS32, ev.sym, ev.val);
            }
            *written_out = 4;
        } else if (imm_size == M68K_SZ_BYTE) {
            if (ev.kind != VAL_CONST) {
                diag_error(&a->diag, loc, "byte immediate must be constant");
                return false;
            }
            m68k_put_be16(dst, (uint16_t)(ev.val & 0xFF));
            *written_out = 2;
        } else {
            if (ev.kind == VAL_CONST) {
                m68k_put_be16(dst, (uint16_t)ev.val);
            } else if (ev.kind == VAL_RELOC) {
                uint16_t val = (ev.sym->kind == SYM_LABEL) ? (uint16_t)(ev.sym->value + ev.val) : (uint16_t)ev.val;
                m68k_put_be16(dst, val);
                section_add_reloc(sec, ext_pc, RELOC_ABS16, ev.sym, ev.val);
            }
            *written_out = 2;
        }
        return true;
    }

    default:
        return true;
    }
}
