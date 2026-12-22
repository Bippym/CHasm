/*
 * CHunk — Clean-Room Amiga Hunk Inspector & M68k Disassembler (C11)
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_VERSION  "0.1.0"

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

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static const char *mem_str(uint32_t flags) {
    if (flags & HUNKF_CHIP) return "CHIP";
    if (flags & HUNKF_FAST) return "FAST";
    return "ANY";
}

static void print_hunk_str(const uint8_t *p, uint32_t longs) {
    size_t n = (size_t)longs * 4;
    while (n > 0 && p[n - 1] == '\0') n--;
    fwrite(p, 1, n, stdout);
}

/* ---- Lightweight M68k Disassembler for HUNK_CODE ---- */
typedef struct SymEntry {
    char *name;
    uint32_t offset;
} SymEntry;

static const char *find_sym_at(const SymEntry *syms, uint32_t count, uint32_t off) {
    for (uint32_t i = 0; i < count; ++i) {
        if (syms[i].offset == off) return syms[i].name;
    }
    return NULL;
}

static uint32_t fmt_ea(const uint8_t *code, uint32_t len, uint32_t ext_pc,
                       uint8_t mode, uint8_t reg, uint8_t imm_bytes, char *out, size_t cap) {
    switch (mode) {
    case 0: snprintf(out, cap, "d%u", reg); return 0;
    case 1: snprintf(out, cap, "a%u", reg); return 0;
    case 2: snprintf(out, cap, "(a%u)", reg); return 0;
    case 3: snprintf(out, cap, "(a%u)+", reg); return 0;
    case 4: snprintf(out, cap, "-(a%u)", reg); return 0;
    case 5: {
        if (ext_pc + 2 > len) { snprintf(out, cap, "?"); return 0; }
        int16_t d = (int16_t)read_be16(code + ext_pc);
        snprintf(out, cap, "%d(a%u)", (int)d, reg);
        return 2;
    }
    case 6: {
        if (ext_pc + 2 > len) { snprintf(out, cap, "?"); return 0; }
        uint16_t ext = read_be16(code + ext_pc);
        if (ext & 0x0100) {
            /* 68020 full extension word (basic decode) */
            uint8_t bdsz = (ext >> 4) & 3;
            uint32_t extra = 2 + (bdsz == 2 ? 2 : (bdsz == 3 ? 4 : 0));
            if (bdsz == 3 && ext_pc + 6 <= len) {
                int32_t bd = (int32_t)read_be32(code + ext_pc + 2);
                snprintf(out, cap, "($%X,a%u)", (uint32_t)bd, reg);
            } else {
                snprintf(out, cap, "(ext,a%u)", reg);
            }
            return extra;
        }
        int8_t d8 = (int8_t)(ext & 0xFF);
        char xr = (ext & 0x8000) ? 'a' : 'd';
        uint8_t xreg = (ext >> 12) & 7;
        char xsz = (ext & 0x0800) ? 'l' : 'w';
        uint8_t sc = 1u << ((ext >> 9) & 3);
        if (sc > 1) snprintf(out, cap, "%d(a%u,%c%u.%c*%u)", (int)d8, reg, xr, xreg, xsz, sc);
        else        snprintf(out, cap, "%d(a%u,%c%u.%c)", (int)d8, reg, xr, xreg, xsz);
        return 2;
    }
    case 7:
        switch (reg) {
        case 0:
            if (ext_pc + 2 > len) { snprintf(out, cap, "?"); return 0; }
            snprintf(out, cap, "$%04X.w", read_be16(code + ext_pc));
            return 2;
        case 1:
            if (ext_pc + 4 > len) { snprintf(out, cap, "?"); return 0; }
            snprintf(out, cap, "$%08X.l", read_be32(code + ext_pc));
            return 4;
        case 2: {
            if (ext_pc + 2 > len) { snprintf(out, cap, "?"); return 0; }
            int16_t d = (int16_t)read_be16(code + ext_pc);
            snprintf(out, cap, "$%X(pc)", (uint32_t)((int32_t)ext_pc + d));
            return 2;
        }
        case 3: {
            if (ext_pc + 2 > len) { snprintf(out, cap, "?"); return 0; }
            uint16_t ext = read_be16(code + ext_pc);
            int8_t d8 = (int8_t)(ext & 0xFF);
            snprintf(out, cap, "$%X(pc,%c%u.%c)", (uint32_t)((int32_t)ext_pc + d8),
                     (ext & 0x8000) ? 'a' : 'd', (ext >> 12) & 7, (ext & 0x0800) ? 'l' : 'w');
            return 2;
        }
        case 4:
            if (imm_bytes == 4 && ext_pc + 4 <= len) {
                snprintf(out, cap, "#$%X", read_be32(code + ext_pc));
                return 4;
            }
            if (ext_pc + 2 <= len) {
                snprintf(out, cap, "#$%X", read_be16(code + ext_pc));
                return 2;
            }
            snprintf(out, cap, "#?");
            return 0;
        }
        break;
    }
    snprintf(out, cap, "?");
    return 0;
}

static uint32_t disasm_one(const uint8_t *code, uint32_t len, uint32_t pc, char *mnem, size_t cap) {
    static const char *cc_names[16] = {
        "t","f","hi","ls","cc","cs","ne","eq","vc","vs","pl","mi","ge","lt","gt","le"
    };
    static const char *bcc_names[16] = {
        "bra","bsr","bhi","bls","bcc","bcs","bne","beq","bvc","bvs","bpl","bmi","bge","blt","bgt","ble"
    };
    static const char *sz_ch[4] = { "b", "w", "l", "?" };

    uint16_t op = read_be16(code + pc);
    uint32_t consumed = 2;
    char ea1[64], ea2[64];

    if (op == 0x4E71) { snprintf(mnem, cap, "nop"); return 2; }
    if (op == 0x4E75) { snprintf(mnem, cap, "rts"); return 2; }
    if (op == 0x4E73) { snprintf(mnem, cap, "rte"); return 2; }
    if (op == 0x4E77) { snprintf(mnem, cap, "rtr"); return 2; }
    if (op == 0x4E70) { snprintf(mnem, cap, "reset"); return 2; }
    if (op == 0x4E76) { snprintf(mnem, cap, "trapv"); return 2; }
    if (op == 0x4AFC) { snprintf(mnem, cap, "illegal"); return 2; }

    /* MOVEQ */
    if ((op & 0xF100) == 0x7000) {
        snprintf(mnem, cap, "moveq   #%d,d%u", (int)(int8_t)(op & 0xFF), (op >> 9) & 7);
        return 2;
    }

    /* Bcc / BRA / BSR */
    if ((op & 0xF000) == 0x6000) {
        uint8_t cc = (op >> 8) & 15;
        int8_t d8 = (int8_t)(op & 0xFF);
        if (d8 == 0 && pc + 4 <= len) {
            int16_t d16 = (int16_t)read_be16(code + pc + 2);
            snprintf(mnem, cap, "%s.w   $%X", bcc_names[cc], (uint32_t)((int32_t)(pc + 2) + d16));
            return 4;
        }
        if ((uint8_t)d8 == 0xFF && pc + 6 <= len) {
            int32_t d32 = (int32_t)read_be32(code + pc + 2);
            snprintf(mnem, cap, "%s.l   $%X", bcc_names[cc], (uint32_t)((int32_t)(pc + 2) + d32));
            return 6;
        }
        snprintf(mnem, cap, "%s.s   $%X", bcc_names[cc], (uint32_t)((int32_t)(pc + 2) + d8));
        return 2;
    }

    /* MOVE / MOVEA */
    uint8_t top2 = (op >> 14) & 3;
    if (top2 == 0 && ((op >> 12) & 3) != 0) {
        uint8_t szc = (op >> 12) & 3;
        uint8_t imm_b = (szc == 2) ? 4 : 2;
        const char *szs = (szc == 1) ? "b" : (szc == 2 ? "l" : "w");
        uint8_t sm = (op >> 3) & 7, sr = op & 7;
        uint8_t dm = (op >> 6) & 7, dr = (op >> 9) & 7;
        consumed += fmt_ea(code, len, pc + consumed, sm, sr, imm_b, ea1, sizeof(ea1));
        consumed += fmt_ea(code, len, pc + consumed, dm, dr, imm_b, ea2, sizeof(ea2));
        snprintf(mnem, cap, "%s.%s  %s,%s", dm == 1 ? "movea" : "move", szs, ea1, ea2);
        return consumed;
    }

    /* LEA */
    if ((op & 0xF1C0) == 0x41C0) {
        consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, 4, ea1, sizeof(ea1));
        snprintf(mnem, cap, "lea     %s,a%u", ea1, (op >> 9) & 7);
        return consumed;
    }

    /* JSR / JMP */
    if ((op & 0xFFC0) == 0x4E80 || (op & 0xFFC0) == 0x4EC0) {
        consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, 4, ea1, sizeof(ea1));
        snprintf(mnem, cap, "%s     %s", (op & 0x0040) ? "jmp" : "jsr", ea1);
        return consumed;
    }

    /* ADDQ / SUBQ / DBcc / Scc */
    if ((op & 0xF000) == 0x5000) {
        if ((op & 0x00F8) == 0x00C8 && pc + 4 <= len) {
            uint8_t cc = (op >> 8) & 15;
            int16_t d16 = (int16_t)read_be16(code + pc + 2);
            snprintf(mnem, cap, "db%s    d%u,$%X", cc == 1 ? "ra" : cc_names[cc], op & 7, (uint32_t)((int32_t)(pc + 2) + d16));
            return 4;
        }
        if ((op & 0x00C0) != 0x00C0) {
            uint8_t q = (op >> 9) & 7; if (q == 0) q = 8;
            uint8_t sz = (op >> 6) & 3;
            consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, 2, ea1, sizeof(ea1));
            snprintf(mnem, cap, "%s.%s  #%u,%s", (op & 0x0100) ? "subq" : "addq", sz_ch[sz], q, ea1);
            return consumed;
        }
    }

    /* MOVEM */
    if ((op & 0xFB80) == 0x4880 && pc + 4 <= len) {
        uint16_t mask = read_be16(code + pc + 2);
        consumed = 4;
        consumed += fmt_ea(code, len, pc + 4, (op >> 3) & 7, op & 7, 4, ea1, sizeof(ea1));
        if (op & 0x0400) snprintf(mnem, cap, "movem.%c %s,#$%04X", (op & 0x40) ? 'l' : 'w', ea1, mask);
        else             snprintf(mnem, cap, "movem.%c #$%04X,%s", (op & 0x40) ? 'l' : 'w', mask, ea1);
        return consumed;
    }

    /* CLR / NEG / NOT / TST */
    if ((op & 0xFF00) == 0x4200 || (op & 0xFF00) == 0x4400 ||
        (op & 0xFF00) == 0x4600 || (op & 0xFF00) == 0x4A00) {
        uint8_t sz = (op >> 6) & 3;
        if (sz < 3) {
            const char *nm = ((op & 0xFF00) == 0x4200) ? "clr"
                           : ((op & 0xFF00) == 0x4400) ? "neg"
                           : ((op & 0xFF00) == 0x4600) ? "not" : "tst";
            consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, 2, ea1, sizeof(ea1));
            snprintf(mnem, cap, "%s.%s   %s", nm, sz_ch[sz], ea1);
            return consumed;
        }
    }

    /* ADD / SUB / CMP / AND / OR */
    uint8_t grp = (op >> 12) & 15;
    if (grp == 0xD || grp == 0x9 || grp == 0xB || grp == 0xC || grp == 0x8) {
        uint8_t om = (op >> 6) & 7;
        uint8_t dn = (op >> 9) & 7;
        const char *nm = (grp == 0xD) ? "add" : (grp == 0x9) ? "sub" : (grp == 0xB) ? "cmp" : (grp == 0xC) ? "and" : "or";
        if (om <= 2) {
            consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, om == 2 ? 4 : 2, ea1, sizeof(ea1));
            snprintf(mnem, cap, "%s.%s   %s,d%u", nm, sz_ch[om], ea1, dn);
            return consumed;
        }
        if ((grp == 0xD || grp == 0x9 || grp == 0xB) && (om == 3 || om == 7)) {
            consumed += fmt_ea(code, len, pc + 2, (op >> 3) & 7, op & 7, om == 7 ? 4 : 2, ea1, sizeof(ea1));
            snprintf(mnem, cap, "%sa.%c  %s,a%u", nm, om == 7 ? 'l' : 'w', ea1, dn);
            return consumed;
        }
    }

    snprintf(mnem, cap, "dc.w    $%04X", op);
    return 2;
}

static void disassemble_hunk(const uint8_t *code, uint32_t len, const SymEntry *syms, uint32_t sym_count) {
    uint32_t pc = 0;
    char mnem[128];
    while (pc + 2 <= len) {
        const char *lbl = find_sym_at(syms, sym_count, pc);
        if (lbl) printf("  %s:\n", lbl);

        uint32_t step = disasm_one(code, len, pc, mnem, sizeof(mnem));
        printf("    %06X: ", pc);
        for (uint32_t i = 0; i < step && i < 6; i += 2) {
            printf("%04X ", read_be16(code + pc + i));
        }
        for (uint32_t i = step; i < 6; i += 2) printf("     ");
        printf(" %s\n", mnem);
        pc += step;
    }
}

int main(int argc, char **argv) {
    bool disasm = false;
    const char *path = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("CHunk %s — Clean-Room Amiga Hunk Inspector & M68k Disassembler\n", CHUNK_VERSION);
            printf("Usage: chunk [-d] <file.o | executable>\n");
            printf("  -d    Disassemble HUNK_CODE sections\n");
            return 0;
        } else if (strcmp(argv[i], "-d") == 0) {
            disasm = true;
        } else {
            path = argv[i];
        }
    }

    if (!path) {
        printf("Usage: chunk [-d] <file.o | executable>\n");
        return 1;
    }

    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "chunk: cannot open '%s'\n", path); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = (uint8_t *)malloc((size_t)sz);
    if (!b) return 1;
    size_t len = fread(b, 1, (size_t)sz, f);
    fclose(f);

    printf("File: %s (%zu bytes)\n", path, len);
    size_t pos = 0;
    uint32_t hunk_idx = 0;

    const uint8_t *cur_code = NULL;
    uint32_t cur_code_len = 0;
    SymEntry *cur_syms = NULL;
    uint32_t cur_sym_count = 0, cur_sym_cap = 0;

    while (pos + 4 <= len) {
        uint32_t raw = read_be32(b + pos); pos += 4;
        uint32_t id = raw & 0x3FFFFFFFu;
        uint32_t mem = raw & (HUNKF_CHIP | HUNKF_FAST);

        if (id == HUNK_HEADER) {
            printf("HUNK_HEADER\n");
            while (pos + 4 <= len) {
                uint32_t nl = read_be32(b + pos); pos += 4;
                if (nl == 0) break;
                pos += (size_t)nl * 4;
            }
            uint32_t n = read_be32(b + pos); pos += 4;
            uint32_t first = read_be32(b + pos); pos += 4;
            uint32_t last = read_be32(b + pos); pos += 4;
            printf("  hunks=%u (first=%u, last=%u)\n", n, first, last);
            for (uint32_t i = 0; i < n && pos + 4 <= len; ++i) {
                uint32_t s = read_be32(b + pos); pos += 4;
                printf("  table[%u]: %u bytes (%s)\n", i, (s & 0x3FFFFFFFu) * 4, mem_str(s));
            }
        } else if (id == HUNK_UNIT) {
            uint32_t nl = read_be32(b + pos); pos += 4;
            printf("HUNK_UNIT \""); print_hunk_str(b + pos, nl); printf("\"\n");
            pos += (size_t)nl * 4;
        } else if (id == HUNK_NAME) {
            uint32_t nl = read_be32(b + pos); pos += 4;
            printf("  HUNK_NAME \""); print_hunk_str(b + pos, nl); printf("\"\n");
            pos += (size_t)nl * 4;
        } else if (id == HUNK_CODE || id == HUNK_DATA || id == HUNK_BSS) {
            uint32_t nl = read_be32(b + pos); pos += 4;
            const char *t = (id == HUNK_CODE) ? "HUNK_CODE" : (id == HUNK_DATA ? "HUNK_DATA" : "HUNK_BSS");
            printf("  [%u] %s (%s): %u bytes\n", hunk_idx++, t, mem_str(mem), nl * 4);
            if (id == HUNK_CODE) { cur_code = b + pos; cur_code_len = nl * 4; }
            if (id != HUNK_BSS) pos += (size_t)nl * 4;
        } else if (id == HUNK_RELOC32) {
            while (pos + 4 <= len) {
                uint32_t cnt = read_be32(b + pos); pos += 4;
                if (cnt == 0) break;
                uint32_t tgt = read_be32(b + pos); pos += 4;
                printf("    HUNK_RELOC32 -> hunk %u (%u entries)\n", tgt, cnt);
                pos += (size_t)cnt * 4;
            }
        } else if (id == HUNK_EXT) {
            uint32_t defs = 0, refs = 0;
            while (pos + 4 <= len) {
                uint32_t hdr = read_be32(b + pos); pos += 4;
                if (hdr == 0) break;
                uint8_t t = (uint8_t)((hdr >> 24) & 0xFF);
                uint32_t nl = hdr & 0x00FFFFFFu;
                pos += (size_t)nl * 4;
                if (t < 128) { pos += 4; defs++; }
                else { uint32_t cnt = read_be32(b + pos); pos += 4 + (size_t)cnt * 4; refs++; }
            }
            printf("    HUNK_EXT (%u defs, %u ref symbols)\n", defs, refs);
        } else if (id == HUNK_SYMBOL) {
            uint32_t cnt = 0;
            while (pos + 4 <= len) {
                uint32_t nl = read_be32(b + pos); pos += 4;
                if (nl == 0) break;
                if (disasm && cur_code) {
                    if (cur_sym_count >= cur_sym_cap) {
                        cur_sym_cap = cur_sym_cap ? cur_sym_cap * 2 : 32;
                        cur_syms = (SymEntry *)realloc(cur_syms, cur_sym_cap * sizeof(SymEntry));
                    }
                    char *nm = (char *)malloc((size_t)nl * 4 + 1);
                    memcpy(nm, b + pos, (size_t)nl * 4);
                    nm[nl * 4] = '\0';
                    cur_syms[cur_sym_count].name = nm;
                    cur_syms[cur_sym_count].offset = read_be32(b + pos + (size_t)nl * 4);
                    cur_sym_count++;
                }
                pos += (size_t)(nl + 1) * 4;
                cnt++;
            }
            printf("    HUNK_SYMBOL (%u symbols)\n", cnt);
        } else if (id == HUNK_DEBUG) {
            uint32_t nl = read_be32(b + pos); pos += 4;
            uint32_t magic = (nl >= 2) ? read_be32(b + pos + 4) : 0;
            printf("    HUNK_DEBUG (%u bytes%s)\n", nl * 4, magic == 0x4C494E45u ? ", LINE" : "");
            pos += (size_t)nl * 4;
        } else if (id == HUNK_END) {
            if (disasm && cur_code && cur_code_len > 0) {
                disassemble_hunk(cur_code, cur_code_len, cur_syms, cur_sym_count);
            }
            for (uint32_t i = 0; i < cur_sym_count; ++i) free(cur_syms[i].name);
            cur_sym_count = 0;
            cur_code = NULL;
            cur_code_len = 0;
            printf("  HUNK_END\n");
        } else {
            printf("  UNKNOWN HUNK 0x%08X at offset 0x%zX\n", raw, pos - 4);
            break;
        }
    }

    free(cur_syms);
    free(b);
    return 0;
}
