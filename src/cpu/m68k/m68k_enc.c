#include "../cpu.h"
#include "m68k_isa.h"
#include "../../syntax/mot/mot_expr.h"

#include <ctype.h>
#include <string.h>

static bool eq_nocase(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool lookup_mnemonic(const char *base, M68kOpcode *op_out, uint8_t *cc_out) {
    *cc_out = 0;

    /* Branches Bcc */
    struct { const char *name; uint8_t cc; } bcc_tbl[] = {
        {"bra", 0}, {"bsr", 1}, {"bhi", 2}, {"bls", 3},
        {"bcc", 4}, {"bhs", 4}, {"bcs", 5}, {"blo", 5},
        {"bne", 6}, {"beq", 7}, {"bvc", 8}, {"bvs", 9},
        {"bpl",10}, {"bmi",11}, {"bge",12}, {"blt",13},
        {"bgt",14}, {"ble",15}
    };
    for (size_t i = 0; i < sizeof(bcc_tbl) / sizeof(bcc_tbl[0]); ++i) {
        if (eq_nocase(base, bcc_tbl[i].name)) {
            *op_out = M68K_OP_BCC;
            *cc_out = bcc_tbl[i].cc;
            return true;
        }
    }

    /* DBcc */
    struct { const char *name; uint8_t cc; } dbcc_tbl[] = {
        {"dbt",  0}, {"dbf",  1}, {"dbra", 1}, {"dbhi", 2}, {"dbls", 3},
        {"dbcc", 4}, {"dbhs", 4}, {"dbcs", 5}, {"dblo", 5},
        {"dbne", 6}, {"dbeq", 7}, {"dbvc", 8}, {"dbvs", 9},
        {"dbpl",10}, {"dbmi",11}, {"dbge",12}, {"dblt",13},
        {"dbgt",14}, {"dble",15}
    };
    for (size_t i = 0; i < sizeof(dbcc_tbl) / sizeof(dbcc_tbl[0]); ++i) {
        if (eq_nocase(base, dbcc_tbl[i].name)) {
            *op_out = M68K_OP_DBCC;
            *cc_out = dbcc_tbl[i].cc;
            return true;
        }
    }

    /* Scc */
    struct { const char *name; uint8_t cc; } scc_tbl[] = {
        {"st",  0}, {"sf",  1}, {"shi", 2}, {"sls", 3},
        {"scc", 4}, {"shs", 4}, {"scs", 5}, {"slo", 5},
        {"sne", 6}, {"seq", 7}, {"svc", 8}, {"svs", 9},
        {"spl",10}, {"smi",11}, {"sge",12}, {"slt",13},
        {"sgt",14}, {"sle",15}
    };
    for (size_t i = 0; i < sizeof(scc_tbl) / sizeof(scc_tbl[0]); ++i) {
        if (eq_nocase(base, scc_tbl[i].name)) {
            *op_out = M68K_OP_SCC;
            *cc_out = scc_tbl[i].cc;
            return true;
        }
    }

    /* TRAPcc (68020) */
    struct { const char *name; uint8_t cc; } trapcc_tbl[] = {
        {"trapt",  0}, {"trapf",  1}, {"traphi", 2}, {"trapls", 3},
        {"trapcc", 4}, {"traphs", 4}, {"trapcs", 5}, {"traplo", 5},
        {"trapne", 6}, {"trapeq", 7}, {"trapvc", 8}, {"trapvs", 9},
        {"trappl",10}, {"trapmi",11}, {"trapge",12}, {"traplt",13},
        {"trapgt",14}, {"traple",15}
    };
    for (size_t i = 0; i < sizeof(trapcc_tbl) / sizeof(trapcc_tbl[0]); ++i) {
        if (eq_nocase(base, trapcc_tbl[i].name)) {
            *op_out = M68K_OP_TRAPCC;
            *cc_out = trapcc_tbl[i].cc;
            return true;
        }
    }

    /* FPU General arithmetic / move / transcendental ops (opmode in cc_out) */
    struct { const char *name; uint8_t opmode; } fgen_tbl[] = {
        {"fmove",  0x00}, {"fint",   0x01}, {"fsinh",  0x02}, {"fintrz", 0x03},
        {"fsqrt",  0x04}, {"flognp1",0x06}, {"fetoxm1",0x08}, {"ftanh",  0x09},
        {"fatan",  0x0A}, {"fasin",  0x0C}, {"fatanh", 0x0D}, {"fsin",   0x0E},
        {"ftan",   0x0F}, {"fetox",  0x10}, {"ftwotox",0x11}, {"ftentox",0x12},
        {"flogn",  0x14}, {"flog10", 0x15}, {"flog2",  0x16}, {"fabs",   0x18},
        {"fcosh",  0x19}, {"fneg",   0x1A}, {"facos",  0x1C}, {"fcos",   0x1D},
        {"fgetexp",0x1E}, {"fgetman",0x1F}, {"fdiv",   0x20}, {"fmod",   0x21},
        {"fadd",   0x22}, {"fmul",   0x23}, {"fsgldiv",0x24}, {"frem",   0x25},
        {"fscale", 0x26}, {"fsglmul",0x27}, {"fsub",   0x28}, {"fcmp",   0x38},
        {"ftst",   0x3A},
        /* 68040/060 single/double rounded ops */
        {"fsmove", 0x40}, {"fssqrt", 0x41}, {"fdmove", 0x44}, {"fdsqrt", 0x45},
        {"fsabs",  0x58}, {"fsneg",  0x5A}, {"fdabs",  0x5C}, {"fdneg",  0x5E},
        {"fsdiv",  0x60}, {"fsadd",  0x62}, {"fsmul",  0x63}, {"fddiv",  0x64},
        {"fdadd",  0x66}, {"fdmul",  0x67}, {"fssub",  0x68}, {"fdsub",  0x6C}
    };
    for (size_t i = 0; i < sizeof(fgen_tbl) / sizeof(fgen_tbl[0]); ++i) {
        if (eq_nocase(base, fgen_tbl[i].name)) {
            *op_out = M68K_OP_FGEN;
            *cc_out = fgen_tbl[i].opmode;
            return true;
        }
    }

    /* FPU FBcc / FScc / FDBcc */
    if ((base[0] == 'f' || base[0] == 'F') && base[1] != '\0') {
        const char *cc_str = NULL;
        M68kOpcode fop = M68K_OP_INVALID;
        if (base[1] == 'b' || base[1] == 'B') { fop = M68K_OP_FBCC; cc_str = base + 2; }
        else if (base[1] == 's' || base[1] == 'S') { fop = M68K_OP_FSCC; cc_str = base + 2; }
        else if ((base[1] == 'd' || base[1] == 'D') && (base[2] == 'b' || base[2] == 'B')) { fop = M68K_OP_FDBCC; cc_str = base + 3; }

        if (cc_str && *cc_str) {
            struct { const char *name; uint8_t fcc; } fcc_tbl[] = {
                {"f",0x00},{"eq",0x01},{"ogt",0x02},{"oge",0x03},{"olt",0x04},{"ole",0x05},{"ogl",0x06},{"or",0x07},
                {"un",0x08},{"ueq",0x09},{"ugt",0x0A},{"uge",0x0B},{"ult",0x0C},{"ule",0x0D},{"ne",0x0E},{"t",0x0F},
                {"sf",0x10},{"seq",0x11},{"gt",0x12},{"ge",0x13},{"lt",0x14},{"le",0x15},{"gl",0x16},{"gle",0x17},
                {"ngle",0x18},{"ngl",0x19},{"nle",0x1A},{"nlt",0x1B},{"nge",0x1C},{"ngt",0x1D},{"sne",0x1E},{"st",0x1F}
            };
            for (size_t i = 0; i < sizeof(fcc_tbl) / sizeof(fcc_tbl[0]); ++i) {
                if (eq_nocase(cc_str, fcc_tbl[i].name)) {
                    *op_out = fop;
                    *cc_out = fcc_tbl[i].fcc;
                    return true;
                }
            }
        }
    }

    /* 68851 PMMU PBcc */
    if ((base[0] == 'p' || base[0] == 'P') && (base[1] == 'b' || base[1] == 'B') && base[2] != '\0') {
        struct { const char *name; uint8_t pcc; } pcc_tbl[] = {
            {"bs",0},{"bc",1},{"ls",2},{"lc",3},{"ss",4},{"sc",5},{"as",6},{"ac",7},
            {"ws",8},{"wc",9},{"is",10},{"ic",11},{"gs",12},{"gc",13},{"cs",14},{"cc",15}
        };
        for (size_t i = 0; i < sizeof(pcc_tbl) / sizeof(pcc_tbl[0]); ++i) {
            if (eq_nocase(base + 2, pcc_tbl[i].name)) {
                *op_out = M68K_OP_PBCC;
                *cc_out = pcc_tbl[i].pcc;
                return true;
            }
        }
    }

    struct { const char *name; M68kOpcode op; } tbl[] = {
        {"move",  M68K_OP_MOVE},  {"movea", M68K_OP_MOVEA}, {"moveq", M68K_OP_MOVEQ},
        {"movem", M68K_OP_MOVEM}, {"movep", M68K_OP_MOVEP}, {"movec", M68K_OP_MOVEC},
        {"moves", M68K_OP_MOVES}, {"lea",   M68K_OP_LEA},   {"pea",   M68K_OP_PEA},
        {"exg",   M68K_OP_EXG},   {"swap",  M68K_OP_SWAP},  {"clr",   M68K_OP_CLR},
        {"ext",   M68K_OP_EXT},   {"extb",  M68K_OP_EXTB},
        {"add",   M68K_OP_ADD},   {"adda",  M68K_OP_ADDA},  {"addi",  M68K_OP_ADDI},
        {"addq",  M68K_OP_ADDQ},  {"addx",  M68K_OP_ADDX},
        {"sub",   M68K_OP_SUB},   {"suba",  M68K_OP_SUBA},  {"subi",  M68K_OP_SUBI},
        {"subq",  M68K_OP_SUBQ},  {"subx",  M68K_OP_SUBX},
        {"cmp",   M68K_OP_CMP},   {"cmpa",  M68K_OP_CMPA},  {"cmpi",  M68K_OP_CMPI},
        {"cmpm",  M68K_OP_CMPM},  {"tst",   M68K_OP_TST},   {"neg",   M68K_OP_NEG},
        {"negx",  M68K_OP_NEGX},  {"abcd",  M68K_OP_ABCD},  {"sbcd",  M68K_OP_SBCD},
        {"nbcd",  M68K_OP_NBCD},
        {"mulu",  M68K_OP_MULU},  {"muls",  M68K_OP_MULS},
        {"divu",  M68K_OP_DIVU},  {"divs",  M68K_OP_DIVS},
        {"divul", M68K_OP_DIVUL}, {"divsl", M68K_OP_DIVSL},
        {"and",   M68K_OP_AND},   {"andi",  M68K_OP_ANDI},
        {"or",    M68K_OP_OR},    {"ori",   M68K_OP_ORI},
        {"eor",   M68K_OP_EOR},   {"eori",  M68K_OP_EORI},  {"not",   M68K_OP_NOT},
        {"asl",   M68K_OP_ASL},   {"asr",   M68K_OP_ASR},   {"lsl",   M68K_OP_LSL},  {"lsr",  M68K_OP_LSR},
        {"roxl",  M68K_OP_ROXL},  {"roxr",  M68K_OP_ROXR},  {"rol",   M68K_OP_ROL},  {"ror",  M68K_OP_ROR},
        {"btst",  M68K_OP_BTST},  {"bchg",  M68K_OP_BCHG},  {"bclr",  M68K_OP_BCLR}, {"bset", M68K_OP_BSET},
        {"bftst", M68K_OP_BFTST}, {"bfextu",M68K_OP_BFEXTU},{"bfchg", M68K_OP_BFCHG},
        {"bfexts",M68K_OP_BFEXTS},{"bfclr", M68K_OP_BFCLR}, {"bfffo", M68K_OP_BFFFO},
        {"bfset", M68K_OP_BFSET}, {"bfins", M68K_OP_BFINS},
        {"jmp",   M68K_OP_JMP},   {"jsr",   M68K_OP_JSR},
        {"rts",   M68K_OP_RTS},   {"rte",   M68K_OP_RTE},   {"rtr",   M68K_OP_RTR},  {"rtd",  M68K_OP_RTD},
        {"nop",   M68K_OP_NOP},   {"reset", M68K_OP_RESET}, {"stop",  M68K_OP_STOP},
        {"trap",  M68K_OP_TRAP},  {"trapv", M68K_OP_TRAPV}, {"illegal", M68K_OP_ILLEGAL},
        {"chk",   M68K_OP_CHK},   {"tas",   M68K_OP_TAS},   {"bkpt",  M68K_OP_BKPT},
        {"cas",   M68K_OP_CAS},   {"cmp2",  M68K_OP_CMP2},  {"chk2",  M68K_OP_CHK2},
        {"pack",  M68K_OP_PACK},  {"unpk",  M68K_OP_UNPK},
        {"link",  M68K_OP_LINK},  {"unlk",  M68K_OP_UNLK},
        {"cinvl", M68K_OP_CINVL}, {"cinvp", M68K_OP_CINVP}, {"cinva", M68K_OP_CINVA},
        {"cpushl",M68K_OP_CPUSHL},{"cpushp",M68K_OP_CPUSHP},{"cpusha",M68K_OP_CPUSHA},
        {"move16",M68K_OP_MOVE16},
        {"pflushn",M68K_OP_PFLUSHN},{"pflush",M68K_OP_PFLUSH},
        {"pflushan",M68K_OP_PFLUSHAN},{"pflusha",M68K_OP_PFLUSHA},
        {"ptestw",M68K_OP_PTESTW},{"ptestr",M68K_OP_PTESTR},
        {"plpaw", M68K_OP_PLPAW}, {"plpar", M68K_OP_PLPAR},
        {"lpstop",M68K_OP_LPSTOP},
        {"fmovecr",M68K_OP_FMOVECR},{"fmovem",M68K_OP_FMOVEM},
        {"fnop",  M68K_OP_FNOP},  {"fsave", M68K_OP_FSAVE}, {"frestore",M68K_OP_FRESTORE},
        {"pmove", M68K_OP_PMOVE}, {"pmovefd",M68K_OP_PMOVEFD},
        {"ploadr",M68K_OP_PLOADR},{"ploadw",M68K_OP_PLOADW},
        {"psave", M68K_OP_PSAVE}, {"prestore",M68K_OP_PRESTORE}
    };
    for (size_t i = 0; i < sizeof(tbl) / sizeof(tbl[0]); ++i) {
        if (eq_nocase(base, tbl[i].name)) {
            *op_out = tbl[i].op;
            return true;
        }
    }
    return false;
}

static uint16_t reverse_mask16(uint16_t m) {
    uint16_t r = 0;
    for (int i = 0; i < 16; ++i) {
        if (m & (1u << i)) r |= (uint16_t)(1u << (15 - i));
    }
    return r;
}

static uint8_t size_bits_2(M68kSize sz) {
    if (sz == M68K_SZ_BYTE) return 0;
    if (sz == M68K_SZ_LONG) return 2;
    return 1; /* default word */
}

static bool m68k_init(Assembly *a) {
    a->opts.big_endian = true;
    return true;
}

/* Split operand string at top-level commas (up to 4 operands) */
static int split_operands(const char *s, char out[4][512]) {
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') return 0;

    int count = 0;
    int depth_p = 0, depth_b = 0, depth_c = 0;
    bool in_sq = false, in_dq = false;
    const char *start = s;

    for (const char *p = s; ; ++p) {
        if (*p == '\'' && !in_dq) in_sq = !in_sq;
        else if (*p == '"' && !in_sq) in_dq = !in_dq;
        else if (!in_sq && !in_dq) {
            if (*p == '(') depth_p++;
            else if (*p == ')') depth_p--;
            else if (*p == '[') depth_b++;
            else if (*p == ']') depth_b--;
            else if (*p == '{') depth_c++;
            else if (*p == '}') depth_c--;
        }

        if (*p == '\0' || (*p == ',' && !in_sq && !in_dq && depth_p == 0 && depth_b == 0 && depth_c == 0)) {
            if (count < 4) {
                size_t l = (size_t)(p - start);
                if (l >= 512) l = 511;
                memcpy(out[count], start, l);
                out[count][l] = '\0';
                count++;
            }
            if (*p == '\0') break;
            start = p + 1;
        }
    }
    return count;
}

static bool m68k_parse_inst(Assembly *a, SourceLoc loc, const char *mnemonic, const char *operands) {
    char base[64];
    M68kSize sz = M68K_SZ_NONE;
    const char *dot = strchr(mnemonic, '.');
    if (dot) {
        size_t blen = (size_t)(dot - mnemonic);
        if (blen >= sizeof(base)) blen = sizeof(base) - 1;
        memcpy(base, mnemonic, blen);
        base[blen] = '\0';
        const char *suf = dot + 1;
        if (eq_nocase(suf, "b")) sz = M68K_SZ_BYTE;
        else if (eq_nocase(suf, "w")) sz = M68K_SZ_WORD;
        else if (eq_nocase(suf, "l")) sz = M68K_SZ_LONG;
        else if (eq_nocase(suf, "s")) sz = M68K_SZ_SHORT;
        else if (eq_nocase(suf, "d")) sz = M68K_SZ_DOUBLE;
        else if (eq_nocase(suf, "x")) sz = M68K_SZ_EXT;
        else if (eq_nocase(suf, "p")) sz = M68K_SZ_PACKED;
        else {
            diag_error(&a->diag, loc, "invalid size suffix '.%s' on '%s'", suf, mnemonic);
            return false;
        }
    } else {
        strncpy(base, mnemonic, sizeof(base) - 1);
        base[sizeof(base) - 1] = '\0';
    }

    M68kOpcode op = M68K_OP_INVALID;
    uint8_t cc = 0;
    if (!lookup_mnemonic(base, &op, &cc)) {
        diag_error(&a->diag, loc, "unknown instruction '%s'", mnemonic);
        return false;
    }

    char op_strs[4][512];
    int nops = split_operands(operands, op_strs);

    M68kInst *inst = (M68kInst *)arena_calloc(&a->arena, 1, sizeof(M68kInst));
    inst->op = op;
    inst->size = sz;
    inst->cc = cc;
    inst->op_count = (uint8_t)nops;

    uint32_t parse_flags = 0;
    if (op == M68K_OP_MOVEM) parse_flags |= M68K_PARSE_REGLIST;
    if (op >= M68K_OP_CINVL && op <= M68K_OP_CPUSHA) parse_flags |= M68K_PARSE_CACHE;
    if (op == M68K_OP_FMOVEM) parse_flags |= M68K_PARSE_FPREGLIST;
    if (op == M68K_OP_PMOVE || op == M68K_OP_PMOVEFD) parse_flags |= M68K_PARSE_PMMUREG;
    if (op == M68K_OP_FGEN && (sz == M68K_SZ_SHORT || sz == M68K_SZ_DOUBLE || sz == M68K_SZ_EXT)) {
        parse_flags |= M68K_PARSE_FPIMM;
    }
    for (int i = 0; i < nops; ++i) {
        if (!m68k_parse_operand(a, op_strs[i], loc, parse_flags, &inst->ops[i])) {
            return false;
        }
    }

    /* Normalize generic mnemonics into specific forms */
    if (op == M68K_OP_MOVE && nops == 2 && inst->ops[1].kind == EA_AN) {
        inst->op = M68K_OP_MOVEA;
    } else if (op == M68K_OP_ADD && nops == 2 && inst->ops[1].kind == EA_AN) {
        inst->op = M68K_OP_ADDA;
    } else if (op == M68K_OP_ADD && nops == 2 && inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_DN) {
        inst->op = M68K_OP_ADDI;
    } else if (op == M68K_OP_SUB && nops == 2 && inst->ops[1].kind == EA_AN) {
        inst->op = M68K_OP_SUBA;
    } else if (op == M68K_OP_SUB && nops == 2 && inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_DN) {
        inst->op = M68K_OP_SUBI;
    } else if (op == M68K_OP_CMP && nops == 2 && inst->ops[1].kind == EA_AN) {
        inst->op = M68K_OP_CMPA;
    } else if (op == M68K_OP_CMP && nops == 2 && inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_DN) {
        inst->op = M68K_OP_CMPI;
    } else if (op == M68K_OP_AND && nops == 2 && inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_DN) {
        inst->op = M68K_OP_ANDI;
    } else if (op == M68K_OP_OR && nops == 2 && inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_DN) {
        inst->op = M68K_OP_ORI;
    } else if (op == M68K_OP_EOR && nops == 2 && inst->ops[0].kind == EA_IMM) {
        inst->op = M68K_OP_EORI;
    }

    /* Default sizes */
    if (inst->size == M68K_SZ_NONE) {
        switch (inst->op) {
        case M68K_OP_MOVEQ:
        case M68K_OP_LEA:
        case M68K_OP_PEA:
        case M68K_OP_EXG:
        case M68K_OP_EXTB:
        case M68K_OP_MOVEC:
        case M68K_OP_DIVUL:
        case M68K_OP_DIVSL:
            inst->size = M68K_SZ_LONG;
            break;
        case M68K_OP_SCC:
        case M68K_OP_BTST:
        case M68K_OP_BCHG:
        case M68K_OP_BCLR:
        case M68K_OP_BSET:
        case M68K_OP_ABCD:
        case M68K_OP_SBCD:
        case M68K_OP_NBCD:
        case M68K_OP_TAS:
            inst->size = M68K_SZ_BYTE;
            break;
        case M68K_OP_BCC:
        case M68K_OP_TRAPCC:
        case M68K_OP_FBCC:
        case M68K_OP_PBCC:
            /* Keep M68K_SZ_NONE */
            break;
        case M68K_OP_FGEN:
        case M68K_OP_FMOVECR:
        case M68K_OP_FMOVEM:
            inst->size = M68K_SZ_EXT;
            break;
        default:
            inst->size = M68K_SZ_WORD;
            break;
        }
    }

    Section *sec = asm_ensure_section(a);
    Atom *at = asm_add_atom(a, sec, ATOM_INST, loc);
    at->u.inst.cpu_data = inst;
    return true;
}

static bool is_bf_op(M68kOpcode op) {
    return op >= M68K_OP_BFTST && op <= M68K_OP_BFINS;
}

static void m68k_optimize_inst(Assembly *a, Section *sec, uint32_t pc, M68kInst *inst) {
    if (a->opts.no_opt) return;

    /* Optimize 0(An) -> (An) except for MOVEP (which requires d16(An)) */
    if (inst->op != M68K_OP_MOVEP) {
        for (int i = 0; i < inst->op_count; ++i) {
            if (inst->ops[i].kind == EA_DISP16 && inst->ops[i].expr) {
                ExprVal ev;
                if (expr_eval(inst->ops[i].expr, sec, pc + 2, &ev) && ev.kind == VAL_CONST && ev.val == 0) {
                    inst->ops[i].kind = EA_IND;
                    inst->ops[i].expr = NULL;
                }
            }
        }
    }

    /* movea.w/.l #0,An -> suba.l An,An (saves 2-4 bytes, CCR unaffected) */
    if (inst->op == M68K_OP_MOVEA && inst->ops[0].kind == EA_IMM && inst->ops[1].kind == EA_AN) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc, &ev) && ev.kind == VAL_CONST && ev.val == 0) {
            inst->op = M68K_OP_SUBA;
            inst->size = M68K_SZ_LONG;
            inst->ops[0] = inst->ops[1];
            return;
        }
    }

    /* cmp/cmpi #0,<ea> -> tst <ea> (saves 2-4 bytes, identical CCR flags) */
    if ((inst->op == M68K_OP_CMP || inst->op == M68K_OP_CMPI) &&
        inst->ops[0].kind == EA_IMM && inst->ops[1].kind != EA_AN) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc, &ev) && ev.kind == VAL_CONST && ev.val == 0) {
            inst->op = M68K_OP_TST;
            inst->ops[0] = inst->ops[1];
            inst->op_count = 1;
            return;
        }
    }

    /* lea d(An),An -> addq.l #d,An / subq.l #(-d),An for d in +/-1..8 (saves 2 bytes, CCR unaffected) */
    if (inst->op == M68K_OP_LEA && inst->ops[0].kind == EA_DISP16 && inst->ops[1].kind == EA_AN &&
        inst->ops[0].reg == inst->ops[1].reg && inst->ops[0].expr) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) && ev.kind == VAL_CONST) {
            if (ev.val >= 1 && ev.val <= 8) {
                inst->op = M68K_OP_ADDQ;
                inst->size = M68K_SZ_LONG;
                inst->ops[0].kind = EA_IMM;
                inst->ops[0].expr = expr_make_int(&a->arena, ev.val);
                return;
            }
            if (ev.val >= -8 && ev.val <= -1) {
                inst->op = M68K_OP_SUBQ;
                inst->size = M68K_SZ_LONG;
                inst->ops[0].kind = EA_IMM;
                inst->ops[0].expr = expr_make_int(&a->arena, -ev.val);
                return;
            }
        }
    }

    /* lea/jmp/jsr abs -> PC-relative when target is in same section within signed 16-bit */
    if ((inst->op == M68K_OP_LEA || inst->op == M68K_OP_JMP || inst->op == M68K_OP_JSR) &&
        inst->ops[0].kind == EA_ABS_L && inst->ops[0].expr) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) && ev.kind == VAL_RELOC && ev.sec == sec) {
            int64_t disp = (ev.sym->value + ev.val) - (int64_t)(pc + 2);
            if (disp >= -32700 && disp <= 32700) {
                inst->ops[0].kind = EA_PC_DISP16;
                inst->opt_pcrel = true;
            }
        }
    }

    /* move.l #imm,Dn -> moveq / moveq+swap / moveq+add.w */
    if (inst->op == M68K_OP_MOVE && inst->size == M68K_SZ_LONG &&
        inst->ops[0].kind == EA_IMM && inst->ops[1].kind == EA_DN) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc, &ev) && ev.kind == VAL_CONST) {
            int32_t v = (int32_t)ev.val;
            if (v >= -128 && v <= 127) {
                inst->op = M68K_OP_MOVEQ;
                return;
            }
            if ((v & 0xFFFF) == 0) {
                int16_t hi = (int16_t)((uint32_t)v >> 16);
                if (hi >= -128 && hi <= 127 && hi != 0) {
                    inst->peephole = M68K_PEEP_MOVEQ_SWAP;
                    inst->peep_imm = (int8_t)hi;
                    return;
                }
            }
            if ((v & 1) == 0 && v >= 128 && v <= 254) {
                inst->peephole = M68K_PEEP_MOVEQ_ADDW;
                inst->peep_imm = (int8_t)(v / 2);
                return;
            }
        }
    }

    /* add/addi/adda #1..8,<ea> -> addq ; sub/subi/suba #1..8,<ea> -> subq */
    if ((inst->op == M68K_OP_ADD || inst->op == M68K_OP_ADDI || inst->op == M68K_OP_ADDA) &&
        inst->ops[0].kind == EA_IMM) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc, &ev) && ev.kind == VAL_CONST &&
            ev.val >= 1 && ev.val <= 8) {
            inst->op = M68K_OP_ADDQ;
        }
    }
    if ((inst->op == M68K_OP_SUB || inst->op == M68K_OP_SUBI || inst->op == M68K_OP_SUBA) &&
        inst->ops[0].kind == EA_IMM) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc, &ev) && ev.kind == VAL_CONST &&
            ev.val >= 1 && ev.val <= 8) {
            inst->op = M68K_OP_SUBQ;
        }
    }
}

static uint8_t fpu_fmt_code(M68kSize sz) {
    switch (sz) {
    case M68K_SZ_LONG:   return 0;
    case M68K_SZ_SHORT:  return 1;
    case M68K_SZ_EXT:    return 2;
    case M68K_SZ_PACKED: return 3;
    case M68K_SZ_WORD:   return 4;
    case M68K_SZ_DOUBLE: return 5;
    case M68K_SZ_BYTE:   return 6;
    default:             return 2;
    }
}

static uint8_t reverse_mask8(uint8_t m) {
    uint8_t r = 0;
    for (int i = 0; i < 8; ++i) {
        if (m & (1u << i)) r |= (uint8_t)(1u << (7 - i));
    }
    return r;
}

static bool is_040_060(const Assembly *a) {
    if (!a->opts.cpu_model) return false;
    return strcmp(a->opts.cpu_model, "68040") == 0 ||
           strcmp(a->opts.cpu_model, "68060") == 0;
}

static bool encode_pmmu_fc(Assembly *a, Section *sec, SourceLoc loc, const M68kOperand *op, uint32_t pc, uint8_t *fc_out) {
    if (op->kind == EA_CTRL_REG && op->ctrl_reg_id == 0x000) { *fc_out = 0x00; return true; } /* sfc */
    if (op->kind == EA_CTRL_REG && op->ctrl_reg_id == 0x001) { *fc_out = 0x01; return true; } /* dfc */
    if (op->kind == EA_DN) { *fc_out = (uint8_t)(0x08 | op->reg); return true; }
    if (op->kind == EA_IMM) {
        ExprVal ev;
        if (!expr_eval(op->expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 0 || ev.val > 7) {
            diag_error(&a->diag, loc, "PMMU function code immediate must be 0..7");
            return false;
        }
        *fc_out = (uint8_t)(0x10 | (ev.val & 7));
        return true;
    }
    diag_error(&a->diag, loc, "invalid PMMU function code operand");
    return false;
}

static bool is_020_plus(const Assembly *a) {
    if (!a->opts.cpu_model) return false;
    return strcmp(a->opts.cpu_model, "68020") == 0 ||
           strcmp(a->opts.cpu_model, "68030") == 0 ||
           strcmp(a->opts.cpu_model, "68040") == 0 ||
           strcmp(a->opts.cpu_model, "68060") == 0;
}

static uint32_t m68k_relax_inst(Assembly *a, Section *sec, Atom *at, bool locked) {
    M68kInst *inst = (M68kInst *)at->u.inst.cpu_data;
    bool is_020 = is_020_plus(a);
    uint32_t pc = at->pc;

    if (!locked) {
        m68k_optimize_inst(a, sec, pc, inst);
    }

    /* Safety guard: if an optimized PC-relative LEA/JMP/JSR ever drifts out of signed 16-bit, widen back */
    if (inst->opt_pcrel && inst->ops[0].kind == EA_PC_DISP16 && inst->ops[0].expr) {
        ExprVal ev;
        if (expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) && ev.kind == VAL_RELOC && ev.sec == sec) {
            int64_t disp = (ev.sym->value + ev.val) - (int64_t)(pc + 2);
            if (disp < -32768 || disp > 32767) {
                inst->ops[0].kind = EA_ABS_L;
                inst->opt_pcrel = false;
            }
        }
    }

    /* On 68020+, promote d(An) with displacement outside signed 16-bit to 32-bit base disp full-ext */
    if (is_020 && inst->op != M68K_OP_MOVEP) {
        for (int i = 0; i < inst->op_count; ++i) {
            if (inst->ops[i].kind == EA_DISP16 && inst->ops[i].expr) {
                ExprVal ev;
                if (expr_eval(inst->ops[i].expr, sec, pc + 2, &ev) && ev.kind == VAL_CONST &&
                    (ev.val < -32768 || ev.val > 32767)) {
                    inst->ops[i].kind = EA_INDEX;
                    inst->ops[i].full_ext = true;
                    inst->ops[i].base_suppress = false;
                    inst->ops[i].idx_suppress = true;
                    inst->ops[i].bd_size = 3;
                }
            }
        }
    }

    switch (inst->op) {
    case M68K_OP_NOP:
    case M68K_OP_RESET:
    case M68K_OP_RTS:
    case M68K_OP_RTE:
    case M68K_OP_RTR:
    case M68K_OP_TRAP:
    case M68K_OP_TRAPV:
    case M68K_OP_ILLEGAL:
    case M68K_OP_BKPT:
    case M68K_OP_UNLK:
    case M68K_OP_MOVEQ:
    case M68K_OP_SWAP:
    case M68K_OP_EXT:
    case M68K_OP_EXTB:
    case M68K_OP_EXG:
    case M68K_OP_ADDX:
    case M68K_OP_SUBX:
    case M68K_OP_CMPM:
    case M68K_OP_ABCD:
    case M68K_OP_SBCD:
    case M68K_OP_CINVL:
    case M68K_OP_CINVP:
    case M68K_OP_CINVA:
    case M68K_OP_CPUSHL:
    case M68K_OP_CPUSHP:
    case M68K_OP_CPUSHA:
    case M68K_OP_PFLUSHN:
    case M68K_OP_PFLUSHAN:
    case M68K_OP_PLPAW:
    case M68K_OP_PLPAR:
        return 2;

    case M68K_OP_PFLUSHA:
        return is_040_060(a) ? 2 : 4;

    case M68K_OP_PFLUSH:
        if (inst->op_count == 1) return 2; /* 68040/060 pflush (An) */
        if (inst->op_count == 2) return 4; /* 68030 pflush fc,#mask */
        return 4 + m68k_ea_ext_size(&inst->ops[2], M68K_SZ_LONG, sec, pc + 4);

    case M68K_OP_PTESTW:
    case M68K_OP_PTESTR:
        if (inst->op_count == 1) return 2; /* 68040/060 ptestr/w (An) */
        return 4 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_LONG, sec, pc + 4);

    case M68K_OP_PMOVE:
    case M68K_OP_PMOVEFD: {
        const M68kOperand *ea = (inst->ops[0].kind == EA_PMMU_REG) ? &inst->ops[1] : &inst->ops[0];
        return 4 + m68k_ea_ext_size(ea, M68K_SZ_LONG, sec, pc + 4);
    }

    case M68K_OP_PLOADR:
    case M68K_OP_PLOADW:
        return 4 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_LONG, sec, pc + 4);

    case M68K_OP_PSAVE:
    case M68K_OP_PRESTORE:
        return 2 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_LONG, sec, pc + 2);

    case M68K_OP_PBCC: {
        if (inst->size == M68K_SZ_WORD) { inst->branch_width = 2; return 4; }
        if (inst->size == M68K_SZ_LONG) { inst->branch_width = 4; return 6; }
        inst->branch_width = 2;
        return 4;
    }

    case M68K_OP_LPSTOP:
        return 6;

    case M68K_OP_MOVE16:
        if (inst->ops[0].kind == EA_POSTINC && inst->ops[1].kind == EA_POSTINC) return 4;
        return 6;

    case M68K_OP_CMP2:
    case M68K_OP_CHK2:
        return 4 + m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 4);

    case M68K_OP_FNOP:
    case M68K_OP_FMOVECR:
        return 4;

    case M68K_OP_FDBCC:
        return 6;

    case M68K_OP_FSAVE:
    case M68K_OP_FRESTORE:
        return 2 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_LONG, sec, pc + 2);

    case M68K_OP_FSCC:
        return 4 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_BYTE, sec, pc + 4);

    case M68K_OP_FBCC: {
        if (inst->size == M68K_SZ_WORD) { inst->branch_width = 2; return 4; }
        if (inst->size == M68K_SZ_LONG) { inst->branch_width = 4; return 6; }
        ExprVal ev;
        if (!a->opts.no_opt && inst->op_count == 1 && inst->ops[0].expr &&
            expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) &&
            ev.kind == VAL_RELOC && ev.sec == sec) {
            int64_t disp = (ev.sym->value + ev.val) - (int64_t)(pc + 2);
            if (!locked && disp >= -32768 && disp <= 32767) {
                inst->branch_width = 2;
                return 4;
            }
            inst->branch_width = 4;
            return 6;
        }
        inst->branch_width = 2;
        return 4;
    }

    case M68K_OP_FMOVEM: {
        const M68kOperand *ea = (inst->ops[0].kind == EA_FPREGLIST || inst->ops[0].kind == EA_FPN || inst->ops[0].kind == EA_FPCTRL)
                              ? &inst->ops[1] : &inst->ops[0];
        return 4 + m68k_ea_ext_size(ea, M68K_SZ_LONG, sec, pc + 4);
    }

    case M68K_OP_FGEN: {
        if (inst->op_count == 1) {
            if (inst->ops[0].kind == EA_FPN) return 4;
            return 4 + m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 4);
        }
        if (inst->ops[0].kind == EA_FPCTRL) {
            return 4 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_LONG, sec, pc + 4);
        }
        if (inst->ops[1].kind == EA_FPCTRL) {
            return 4 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_LONG, sec, pc + 4);
        }
        if (inst->ops[0].kind == EA_FPN && inst->ops[1].kind == EA_FPN) {
            return 4;
        }
        if (inst->ops[0].kind == EA_FPN) {
            /* fmove.<fmt> FPn,<ea> */
            return 4 + m68k_ea_ext_size(&inst->ops[1], inst->size, sec, pc + 4);
        }
        /* f<op>.<fmt> <ea>,FPn */
        return 4 + m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 4);
    }

    case M68K_OP_STOP:
    case M68K_OP_RTD:
    case M68K_OP_DBCC:
    case M68K_OP_MOVEP:
    case M68K_OP_MOVEC:
    case M68K_OP_PACK:
    case M68K_OP_UNPK:
        return 4;

    case M68K_OP_LINK:
        return (inst->size == M68K_SZ_LONG) ? 6 : 4;

    case M68K_OP_TRAPCC:
        if (inst->op_count == 0) return 2;
        return (inst->size == M68K_SZ_LONG) ? 6 : 4;

    case M68K_OP_BCC: {
        if (inst->size == M68K_SZ_BYTE || inst->size == M68K_SZ_SHORT) {
            inst->branch_width = 1;
            return 2;
        }
        if (inst->size == M68K_SZ_WORD) {
            inst->branch_width = 2;
            return 4;
        }
        if (inst->size == M68K_SZ_LONG) {
            inst->branch_width = 4;
            return 6;
        }
        if (a->opts.no_opt) {
            inst->branch_width = 2;
            return 4;
        }
        ExprVal ev;
        if (inst->op_count == 1 && inst->ops[0].expr &&
            expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) &&
            ev.kind == VAL_RELOC && ev.sec == sec) {
            int64_t disp = (ev.sym->value + ev.val) - (int64_t)(pc + 2);
            if (!locked && disp != 0 && disp >= -128 && disp <= 127 && (!is_020 || disp != -1)) {
                inst->branch_width = 1;
                return 2;
            }
            if (disp >= -32768 && disp <= 32767) {
                inst->branch_width = 2;
                return 4;
            }
            if (is_020) {
                inst->branch_width = 4;
                return 6;
            }
        }
        inst->branch_width = 2;
        return 4;
    }

    case M68K_OP_MOVE:
    case M68K_OP_MOVEA: {
        if (inst->peephole != M68K_PEEP_NONE) return 4;
        if (inst->ops[0].kind == EA_USP || inst->ops[1].kind == EA_USP) return 2;
        if (inst->ops[0].kind == EA_CCR || inst->ops[0].kind == EA_SR) {
            return 2 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_WORD, sec, pc + 2);
        }
        if (inst->ops[1].kind == EA_CCR || inst->ops[1].kind == EA_SR) {
            return 2 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_WORD, sec, pc + 2);
        }
        uint32_t e0 = m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 2);
        uint32_t e1 = m68k_ea_ext_size(&inst->ops[1], inst->size, sec, pc + 2 + e0);
        return 2 + e0 + e1;
    }

    case M68K_OP_MOVEM: {
        const M68kOperand *ea = (inst->ops[0].kind == EA_REGLIST || inst->ops[0].kind == EA_DN || inst->ops[0].kind == EA_AN)
                              ? &inst->ops[1] : &inst->ops[0];
        return 4 + m68k_ea_ext_size(ea, inst->size, sec, pc + 4);
    }

    case M68K_OP_MOVES: {
        const M68kOperand *ea = (inst->ops[0].kind == EA_DN || inst->ops[0].kind == EA_AN)
                              ? &inst->ops[1] : &inst->ops[0];
        return 4 + m68k_ea_ext_size(ea, inst->size, sec, pc + 4);
    }

    case M68K_OP_CAS:
        return 4 + m68k_ea_ext_size(&inst->ops[2], inst->size, sec, pc + 4);

    case M68K_OP_BFTST:
    case M68K_OP_BFEXTU:
    case M68K_OP_BFCHG:
    case M68K_OP_BFEXTS:
    case M68K_OP_BFCLR:
    case M68K_OP_BFFFO:
    case M68K_OP_BFSET:
    case M68K_OP_BFINS: {
        const M68kOperand *ea = (inst->op == M68K_OP_BFINS) ? &inst->ops[1] : &inst->ops[0];
        return 4 + m68k_ea_ext_size(ea, M68K_SZ_LONG, sec, pc + 4);
    }

    case M68K_OP_MULU:
    case M68K_OP_MULS:
    case M68K_OP_DIVU:
    case M68K_OP_DIVS:
    case M68K_OP_DIVUL:
    case M68K_OP_DIVSL:
        if (inst->size == M68K_SZ_LONG || inst->op == M68K_OP_DIVUL || inst->op == M68K_OP_DIVSL ||
            (inst->op_count == 2 && inst->ops[1].kind == EA_REGPAIR)) {
            return 4 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_LONG, sec, pc + 4);
        }
        return 2 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_WORD, sec, pc + 2);

    case M68K_OP_LEA:
    case M68K_OP_PEA:
    case M68K_OP_JMP:
    case M68K_OP_JSR:
    case M68K_OP_CLR:
    case M68K_OP_TST:
    case M68K_OP_NEG:
    case M68K_OP_NEGX:
    case M68K_OP_NOT:
    case M68K_OP_NBCD:
    case M68K_OP_TAS:
    case M68K_OP_SCC:
        return 2 + m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 2);

    case M68K_OP_CHK:
        return 2 + m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 2);

    case M68K_OP_ADD:
    case M68K_OP_ADDA:
    case M68K_OP_SUB:
    case M68K_OP_SUBA:
    case M68K_OP_CMP:
    case M68K_OP_CMPA:
    case M68K_OP_AND:
    case M68K_OP_OR:
    case M68K_OP_EOR: {
        uint32_t e0 = m68k_ea_ext_size(&inst->ops[0], inst->size, sec, pc + 2);
        uint32_t e1 = m68k_ea_ext_size(&inst->ops[1], inst->size, sec, pc + 2 + e0);
        return 2 + e0 + e1;
    }

    case M68K_OP_ADDI:
    case M68K_OP_SUBI:
    case M68K_OP_CMPI:
    case M68K_OP_ANDI:
    case M68K_OP_ORI:
    case M68K_OP_EORI: {
        if (inst->ops[1].kind == EA_CCR || inst->ops[1].kind == EA_SR) return 4;
        uint32_t imsz = (inst->size == M68K_SZ_LONG) ? 4 : 2;
        return 2 + imsz + m68k_ea_ext_size(&inst->ops[1], inst->size, sec, pc + 2 + imsz);
    }

    case M68K_OP_ADDQ:
    case M68K_OP_SUBQ:
        return 2 + m68k_ea_ext_size(&inst->ops[1], inst->size, sec, pc + 2);

    case M68K_OP_ASL:
    case M68K_OP_ASR:
    case M68K_OP_LSL:
    case M68K_OP_LSR:
    case M68K_OP_ROXL:
    case M68K_OP_ROXR:
    case M68K_OP_ROL:
    case M68K_OP_ROR:
        if (inst->op_count == 1) {
            return 2 + m68k_ea_ext_size(&inst->ops[0], M68K_SZ_WORD, sec, pc + 2);
        }
        return 2;

    case M68K_OP_BTST:
    case M68K_OP_BCHG:
    case M68K_OP_BCLR:
    case M68K_OP_BSET:
        if (inst->ops[0].kind == EA_IMM) {
            return 4 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_BYTE, sec, pc + 4);
        }
        return 2 + m68k_ea_ext_size(&inst->ops[1], M68K_SZ_BYTE, sec, pc + 2);

    default:
        return 2;
    }
}

static bool m68k_emit_inst(Assembly *a, Section *sec, Atom *at, uint8_t *dst) {
    M68kInst *inst = (M68kInst *)at->u.inst.cpu_data;
    SourceLoc loc = at->loc;
    uint32_t pc = at->pc;
    uint32_t w = 0;

    switch (inst->op) {
    case M68K_OP_RESET:   m68k_put_be16(dst, 0x4E70); return true;
    case M68K_OP_NOP:     m68k_put_be16(dst, 0x4E71); return true;
    case M68K_OP_RTE:     m68k_put_be16(dst, 0x4E73); return true;
    case M68K_OP_RTS:     m68k_put_be16(dst, 0x4E75); return true;
    case M68K_OP_TRAPV:   m68k_put_be16(dst, 0x4E76); return true;
    case M68K_OP_RTR:     m68k_put_be16(dst, 0x4E77); return true;
    case M68K_OP_ILLEGAL: m68k_put_be16(dst, 0x4AFC); return true;

    case M68K_OP_STOP:
    case M68K_OP_RTD: {
        ExprVal ev;
        if (inst->op_count != 1 || inst->ops[0].kind != EA_IMM ||
            !expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "stop/rtd requires #imm16");
            return false;
        }
        m68k_put_be16(dst, (inst->op == M68K_OP_STOP) ? 0x4E72 : 0x4E74);
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)ev.val);
        return true;
    }

    case M68K_OP_BKPT: {
        ExprVal ev;
        if (inst->op_count != 1 || inst->ops[0].kind != EA_IMM ||
            !expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 0 || ev.val > 7) {
            diag_error(&a->diag, loc, "bkpt requires #0..#7");
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0x4848 | (ev.val & 7)));
        return true;
    }

    case M68K_OP_TRAP: {
        ExprVal ev;
        if (inst->op_count != 1 || inst->ops[0].kind != EA_IMM ||
            !expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 0 || ev.val > 15) {
            diag_error(&a->diag, loc, "trap requires #0..#15");
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0x4E40 | (ev.val & 15)));
        return true;
    }

    case M68K_OP_TRAPCC: {
        if (inst->op_count == 0) {
            m68k_put_be16(dst, (uint16_t)(0x50FC | (inst->cc << 8)));
            return true;
        }
        ExprVal ev;
        if (inst->ops[0].kind != EA_IMM || !expr_eval(inst->ops[0].expr, sec, pc + 2, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "trapcc requires immediate operand");
            return false;
        }
        if (inst->size == M68K_SZ_LONG) {
            m68k_put_be16(dst, (uint16_t)(0x50FB | (inst->cc << 8)));
            m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)ev.val);
        } else {
            m68k_put_be16(dst, (uint16_t)(0x50FA | (inst->cc << 8)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)ev.val);
        }
        return true;
    }

    case M68K_OP_LINK: {
        ExprVal ev;
        if (inst->op_count != 2 || inst->ops[0].kind != EA_AN || inst->ops[1].kind != EA_IMM ||
            !expr_eval(inst->ops[1].expr, sec, pc + 2, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "link requires An,#disp");
            return false;
        }
        if (inst->size == M68K_SZ_LONG) {
            m68k_put_be16(dst, (uint16_t)(0x4808 | inst->ops[0].reg));
            m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)(int32_t)ev.val);
        } else {
            m68k_put_be16(dst, (uint16_t)(0x4E50 | inst->ops[0].reg));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)ev.val);
        }
        return true;
    }

    case M68K_OP_UNLK:
        if (inst->op_count != 1 || inst->ops[0].kind != EA_AN) {
            diag_error(&a->diag, loc, "unlk requires An");
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0x4E58 | inst->ops[0].reg));
        return true;

    case M68K_OP_SWAP:
        m68k_put_be16(dst, (uint16_t)(0x4840 | inst->ops[0].reg));
        return true;

    case M68K_OP_EXT:
        m68k_put_be16(dst, (uint16_t)((inst->size == M68K_SZ_LONG ? 0x48C0 : 0x4880) | inst->ops[0].reg));
        return true;

    case M68K_OP_EXTB:
        m68k_put_be16(dst, (uint16_t)(0x49C0 | inst->ops[0].reg));
        return true;

    case M68K_OP_EXG: {
        uint16_t opmode = 0;
        uint8_t rx = 0, ry = 0;
        if (inst->ops[0].kind == EA_DN && inst->ops[1].kind == EA_DN) {
            opmode = 0x0040; rx = inst->ops[0].reg; ry = inst->ops[1].reg;
        } else if (inst->ops[0].kind == EA_AN && inst->ops[1].kind == EA_AN) {
            opmode = 0x0048; rx = inst->ops[0].reg; ry = inst->ops[1].reg;
        } else if (inst->ops[0].kind == EA_DN && inst->ops[1].kind == EA_AN) {
            opmode = 0x0088; rx = inst->ops[0].reg; ry = inst->ops[1].reg;
        } else if (inst->ops[0].kind == EA_AN && inst->ops[1].kind == EA_DN) {
            opmode = 0x0088; rx = inst->ops[1].reg; ry = inst->ops[0].reg;
        } else {
            diag_error(&a->diag, loc, "invalid operands for exg");
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0xC100 | (rx << 9) | opmode | ry));
        return true;
    }

    case M68K_OP_MOVEQ: {
        ExprVal ev;
        if (inst->op_count != 2 || inst->ops[0].kind != EA_IMM || inst->ops[1].kind != EA_DN ||
            !expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "moveq requires #imm8,Dn");
            return false;
        }
        if (ev.val < -128 || ev.val > 255) {
            diag_error(&a->diag, loc, "moveq immediate out of range (%lld)", (long long)ev.val);
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0x7000 | (inst->ops[1].reg << 9) | (ev.val & 0xFF)));
        return true;
    }

    case M68K_OP_MOVE:
    case M68K_OP_MOVEA: {
        if (inst->peephole == M68K_PEEP_MOVEQ_SWAP) {
            uint8_t dn = inst->ops[1].reg;
            m68k_put_be16(dst, (uint16_t)(0x7000 | (dn << 9) | ((uint8_t)inst->peep_imm)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x4840 | dn));
            return true;
        }
        if (inst->peephole == M68K_PEEP_MOVEQ_ADDW) {
            uint8_t dn = inst->ops[1].reg;
            m68k_put_be16(dst, (uint16_t)(0x7000 | (dn << 9) | ((uint8_t)inst->peep_imm)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0xD040 | (dn << 9) | dn));
            return true;
        }
        if (inst->op_count != 2) { diag_error(&a->diag, loc, "move requires 2 operands"); return false; }
        /* Special register moves: USP, SR, CCR */
        if (inst->ops[1].kind == EA_USP && inst->ops[0].kind == EA_AN) {
            m68k_put_be16(dst, (uint16_t)(0x4E60 | inst->ops[0].reg));
            return true;
        }
        if (inst->ops[0].kind == EA_USP && inst->ops[1].kind == EA_AN) {
            m68k_put_be16(dst, (uint16_t)(0x4E68 | inst->ops[1].reg));
            return true;
        }
        if (inst->ops[1].kind == EA_CCR) {
            m68k_put_be16(dst, (uint16_t)(0x44C0 | m68k_ea_bits(&inst->ops[0])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        if (inst->ops[0].kind == EA_CCR) {
            m68k_put_be16(dst, (uint16_t)(0x42C0 | m68k_ea_bits(&inst->ops[1])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        if (inst->ops[1].kind == EA_SR) {
            m68k_put_be16(dst, (uint16_t)(0x46C0 | m68k_ea_bits(&inst->ops[0])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        if (inst->ops[0].kind == EA_SR) {
            m68k_put_be16(dst, (uint16_t)(0x40C0 | m68k_ea_bits(&inst->ops[1])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }

        uint16_t szbits = (inst->size == M68K_SZ_BYTE) ? 1 : (inst->size == M68K_SZ_LONG ? 2 : 3);
        uint8_t src_ea = m68k_ea_bits(&inst->ops[0]);
        uint8_t dst_ea = m68k_ea_bits(&inst->ops[1]);
        uint8_t dst_mode = (dst_ea >> 3) & 7;
        uint8_t dst_reg = dst_ea & 7;
        uint16_t opw = (uint16_t)((szbits << 12) | (dst_reg << 9) | (dst_mode << 6) | src_ea);
        m68k_put_be16(dst, opw);
        uint32_t off = 2;
        if (!m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + off, dst ? dst + off : NULL, &w)) return false;
        off += w;
        if (!m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + off, dst ? dst + off : NULL, &w)) return false;
        return true;
    }

    case M68K_OP_MOVEP: {
        bool reg_to_mem = (inst->ops[0].kind == EA_DN);
        const M68kOperand *dn = reg_to_mem ? &inst->ops[0] : &inst->ops[1];
        const M68kOperand *mem = reg_to_mem ? &inst->ops[1] : &inst->ops[0];
        if (dn->kind != EA_DN || (mem->kind != EA_DISP16 && mem->kind != EA_IND)) {
            diag_error(&a->diag, loc, "movep requires Dn,d16(An) or d16(An),Dn");
            return false;
        }
        int64_t disp = 0;
        if (mem->kind == EA_DISP16 && mem->expr) {
            ExprVal ev;
            if (!expr_eval(mem->expr, sec, pc + 2, &ev) || ev.kind != VAL_CONST) {
                diag_error(&a->diag, loc, "movep displacement must be constant");
                return false;
            }
            disp = ev.val;
        }
        uint16_t opmode = (uint16_t)((reg_to_mem ? 6 : 4) | (inst->size == M68K_SZ_LONG ? 1 : 0));
        m68k_put_be16(dst, (uint16_t)(0x0008 | (dn->reg << 9) | (opmode << 6) | mem->reg));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)disp);
        return true;
    }

    case M68K_OP_MOVEC: {
        bool to_ctrl = (inst->ops[1].kind == EA_CTRL_REG || inst->ops[1].kind == EA_USP);
        const M68kOperand *rn = to_ctrl ? &inst->ops[0] : &inst->ops[1];
        const M68kOperand *rc = to_ctrl ? &inst->ops[1] : &inst->ops[0];
        if ((rn->kind != EA_DN && rn->kind != EA_AN) ||
            (rc->kind != EA_CTRL_REG && rc->kind != EA_USP)) {
            diag_error(&a->diag, loc, "movec requires Rn,Rc or Rc,Rn");
            return false;
        }
        m68k_put_be16(dst, to_ctrl ? 0x4E7B : 0x4E7A);
        uint16_t ext = (uint16_t)(((rn->kind == EA_AN ? 1u : 0u) << 15) | (rn->reg << 12) | (rc->ctrl_reg_id & 0x0FFF));
        m68k_put_be16(dst ? dst + 2 : NULL, ext);
        return true;
    }

    case M68K_OP_MOVES: {
        bool to_mem = (inst->ops[0].kind == EA_DN || inst->ops[0].kind == EA_AN);
        const M68kOperand *rn = to_mem ? &inst->ops[0] : &inst->ops[1];
        const M68kOperand *ea = to_mem ? &inst->ops[1] : &inst->ops[0];
        m68k_put_be16(dst, (uint16_t)(0x0E00 | (size_bits_2(inst->size) << 6) | m68k_ea_bits(ea)));
        uint16_t ext = (uint16_t)(((rn->kind == EA_AN ? 1u : 0u) << 15) | (rn->reg << 12) | (to_mem ? 0x0800 : 0));
        m68k_put_be16(dst ? dst + 2 : NULL, ext);
        return m68k_emit_ea_ext(a, sec, loc, ea, inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_MOVEM: {
        bool mem_to_reg = false;
        uint16_t mask = 0;
        const M68kOperand *ea = NULL;

        if (inst->ops[0].kind == EA_REGLIST) {
            mask = inst->ops[0].reglist_mask; ea = &inst->ops[1]; mem_to_reg = false;
        } else if (inst->ops[1].kind == EA_REGLIST) {
            mask = inst->ops[1].reglist_mask; ea = &inst->ops[0]; mem_to_reg = true;
        } else if (inst->ops[0].kind == EA_DN || inst->ops[0].kind == EA_AN) {
            mask = (uint16_t)(1u << (inst->ops[0].reg + (inst->ops[0].kind == EA_AN ? 8 : 0)));
            ea = &inst->ops[1]; mem_to_reg = false;
        } else if (inst->ops[1].kind == EA_DN || inst->ops[1].kind == EA_AN) {
            mask = (uint16_t)(1u << (inst->ops[1].reg + (inst->ops[1].kind == EA_AN ? 8 : 0)));
            ea = &inst->ops[0]; mem_to_reg = true;
        } else {
            diag_error(&a->diag, loc, "invalid operands for movem");
            return false;
        }

        if (!mem_to_reg && ea->kind == EA_PREDEC) {
            mask = reverse_mask16(mask);
        }
        uint16_t opw = (uint16_t)(0x4880 | (mem_to_reg ? 0x0400 : 0) |
                                  (inst->size == M68K_SZ_LONG ? 0x0040 : 0) | m68k_ea_bits(ea));
        m68k_put_be16(dst, opw);
        m68k_put_be16(dst ? dst + 2 : NULL, mask);
        return m68k_emit_ea_ext(a, sec, loc, ea, inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_LEA:
        m68k_put_be16(dst, (uint16_t)(0x41C0 | (inst->ops[1].reg << 9) | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_PEA:
        m68k_put_be16(dst, (uint16_t)(0x4840 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_JMP:
        m68k_put_be16(dst, (uint16_t)(0x4EC0 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_JSR:
        m68k_put_be16(dst, (uint16_t)(0x4E80 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_NBCD:
        m68k_put_be16(dst, (uint16_t)(0x4800 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_BYTE, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_TAS:
        m68k_put_be16(dst, (uint16_t)(0x4AC0 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_BYTE, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_CHK: {
        uint16_t szbits = (inst->size == M68K_SZ_LONG) ? 0x0100 : 0x0180;
        m68k_put_be16(dst, (uint16_t)(0x4000 | (inst->ops[1].reg << 9) | szbits | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_CLR:
    case M68K_OP_NEG:
    case M68K_OP_NEGX:
    case M68K_OP_NOT:
    case M68K_OP_TST: {
        uint16_t base_op = (inst->op == M68K_OP_NEGX) ? 0x4000
                         : (inst->op == M68K_OP_CLR)  ? 0x4200
                         : (inst->op == M68K_OP_NEG)  ? 0x4400
                         : (inst->op == M68K_OP_NOT)  ? 0x4600 : 0x4A00;
        m68k_put_be16(dst, (uint16_t)(base_op | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_SCC:
        m68k_put_be16(dst, (uint16_t)(0x50C0 | (inst->cc << 8) | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_BYTE, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_ADDX:
    case M68K_OP_SUBX: {
        uint16_t base_op = (inst->op == M68K_OP_ADDX) ? 0xD100 : 0x9100;
        uint16_t rm = (inst->ops[0].kind == EA_PREDEC) ? 0x0008 : 0;
        m68k_put_be16(dst, (uint16_t)(base_op | (inst->ops[1].reg << 9) | (size_bits_2(inst->size) << 6) | rm | inst->ops[0].reg));
        return true;
    }

    case M68K_OP_CMPM:
        m68k_put_be16(dst, (uint16_t)(0xB108 | (inst->ops[1].reg << 9) | (size_bits_2(inst->size) << 6) | inst->ops[0].reg));
        return true;

    case M68K_OP_ABCD:
    case M68K_OP_SBCD: {
        uint16_t base_op = (inst->op == M68K_OP_ABCD) ? 0xC100 : 0x8100;
        uint16_t rm = (inst->ops[0].kind == EA_PREDEC) ? 0x0008 : 0;
        m68k_put_be16(dst, (uint16_t)(base_op | (inst->ops[1].reg << 9) | rm | inst->ops[0].reg));
        return true;
    }

    case M68K_OP_PACK:
    case M68K_OP_UNPK: {
        ExprVal ev;
        if (inst->op_count != 3 || inst->ops[2].kind != EA_IMM ||
            !expr_eval(inst->ops[2].expr, sec, pc + 2, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "pack/unpk requires 3 operands with #adj");
            return false;
        }
        uint16_t base_op = (inst->op == M68K_OP_PACK) ? 0x8140 : 0x8180;
        uint16_t rm = (inst->ops[0].kind == EA_PREDEC) ? 0x0008 : 0;
        m68k_put_be16(dst, (uint16_t)(base_op | (inst->ops[1].reg << 9) | rm | inst->ops[0].reg));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)ev.val);
        return true;
    }

    case M68K_OP_CAS: {
        uint16_t sz_cas = (inst->size == M68K_SZ_BYTE) ? 1 : (inst->size == M68K_SZ_LONG ? 3 : 2);
        m68k_put_be16(dst, (uint16_t)(0x08C0 | (sz_cas << 9) | m68k_ea_bits(&inst->ops[2])));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)((inst->ops[1].reg << 6) | inst->ops[0].reg));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[2], inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_CMP2:
    case M68K_OP_CHK2: {
        uint16_t szbits = size_bits_2(inst->size);
        m68k_put_be16(dst, (uint16_t)(0x00C0 | (szbits << 9) | m68k_ea_bits(&inst->ops[0])));
        uint16_t ext = (uint16_t)(((inst->ops[1].kind == EA_AN ? 1u : 0u) << 15) |
                                  (inst->ops[1].reg << 12) |
                                  (inst->op == M68K_OP_CHK2 ? 0x0800 : 0));
        m68k_put_be16(dst ? dst + 2 : NULL, ext);
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_CINVL:
    case M68K_OP_CINVP:
    case M68K_OP_CINVA:
    case M68K_OP_CPUSHL:
    case M68K_OP_CPUSHP:
    case M68K_OP_CPUSHA: {
        bool is_push = (inst->op >= M68K_OP_CPUSHL);
        uint16_t scope = (inst->op == M68K_OP_CINVL || inst->op == M68K_OP_CPUSHL) ? 1
                       : (inst->op == M68K_OP_CINVP || inst->op == M68K_OP_CPUSHP) ? 2 : 3;
        if (inst->ops[0].kind != EA_CACHE) {
            diag_error(&a->diag, loc, "cinv/cpush requires cache specifier (nc, dc, ic, bc)");
            return false;
        }
        uint16_t an = 0;
        if (scope != 3) {
            if (inst->op_count != 2 || inst->ops[1].kind != EA_IND) {
                diag_error(&a->diag, loc, "cinvl/cinvp/cpushl/cpushp requires <cache>,(An)");
                return false;
            }
            an = inst->ops[1].reg;
        }
        uint16_t opw = (uint16_t)(0xF400 | (inst->ops[0].reg << 6) | (is_push ? 0x0020 : 0) | (scope << 3) | an);
        m68k_put_be16(dst, opw);
        return true;
    }

    case M68K_OP_MOVE16: {
        const M68kOperand *s = &inst->ops[0], *d = &inst->ops[1];
        if (s->kind == EA_POSTINC && d->kind == EA_POSTINC) {
            m68k_put_be16(dst, (uint16_t)(0xF620 | s->reg));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x8000 | (d->reg << 12)));
            return true;
        }
        uint16_t opw = 0;
        const M68kOperand *abs_op = NULL;
        if (s->kind == EA_POSTINC && (d->kind == EA_ABS_L || d->kind == EA_ABS_W)) {
            opw = (uint16_t)(0xF600 | s->reg); abs_op = d;
        } else if ((s->kind == EA_ABS_L || s->kind == EA_ABS_W) && d->kind == EA_POSTINC) {
            opw = (uint16_t)(0xF608 | d->reg); abs_op = s;
        } else if (s->kind == EA_IND && (d->kind == EA_ABS_L || d->kind == EA_ABS_W)) {
            opw = (uint16_t)(0xF610 | s->reg); abs_op = d;
        } else if ((s->kind == EA_ABS_L || s->kind == EA_ABS_W) && d->kind == EA_IND) {
            opw = (uint16_t)(0xF618 | d->reg); abs_op = s;
        } else {
            diag_error(&a->diag, loc, "invalid operands for move16");
            return false;
        }
        m68k_put_be16(dst, opw);
        M68kOperand abs_l = *abs_op;
        abs_l.kind = EA_ABS_L;
        return m68k_emit_ea_ext(a, sec, loc, &abs_l, M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_PFLUSHN:  m68k_put_be16(dst, (uint16_t)(0xF500 | inst->ops[0].reg)); return true;
    case M68K_OP_PFLUSHAN: m68k_put_be16(dst, 0xF510); return true;
    case M68K_OP_PLPAW:    m68k_put_be16(dst, (uint16_t)(0xF588 | inst->ops[0].reg)); return true;
    case M68K_OP_PLPAR:    m68k_put_be16(dst, (uint16_t)(0xF5C8 | inst->ops[0].reg)); return true;

    case M68K_OP_PFLUSHA:
        if (is_040_060(a)) {
            m68k_put_be16(dst, 0xF518);
        } else {
            m68k_put_be16(dst, 0xF000);
            m68k_put_be16(dst ? dst + 2 : NULL, 0x2400);
        }
        return true;

    case M68K_OP_PFLUSH: {
        if (inst->op_count == 1) {
            m68k_put_be16(dst, (uint16_t)(0xF508 | inst->ops[0].reg));
            return true;
        }
        uint8_t fc = 0;
        if (!encode_pmmu_fc(a, sec, loc, &inst->ops[0], pc, &fc)) return false;
        ExprVal mv;
        if (inst->ops[1].kind != EA_IMM || !expr_eval(inst->ops[1].expr, sec, pc, &mv) ||
            mv.kind != VAL_CONST || mv.val < 0 || mv.val > 7) {
            diag_error(&a->diag, loc, "pflush mask must be #0..#7");
            return false;
        }
        if (inst->op_count == 2) {
            m68k_put_be16(dst, 0xF000);
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x3000 | ((mv.val & 7) << 5) | fc));
            return true;
        }
        m68k_put_be16(dst, (uint16_t)(0xF000 | m68k_ea_bits(&inst->ops[2])));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x3800 | ((mv.val & 7) << 5) | fc));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[2], M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_PTESTW:
    case M68K_OP_PTESTR: {
        bool is_read = (inst->op == M68K_OP_PTESTR);
        if (inst->op_count == 1) {
            m68k_put_be16(dst, (uint16_t)((is_read ? 0xF568 : 0xF548) | inst->ops[0].reg));
            return true;
        }
        uint8_t fc = 0;
        if (!encode_pmmu_fc(a, sec, loc, &inst->ops[0], pc, &fc)) return false;
        ExprVal lv;
        if (inst->op_count < 3 || inst->ops[2].kind != EA_IMM ||
            !expr_eval(inst->ops[2].expr, sec, pc, &lv) || lv.kind != VAL_CONST || lv.val < 0 || lv.val > 7) {
            diag_error(&a->diag, loc, "ptest level must be #0..#7");
            return false;
        }
        uint16_t a_bit = 0, an = 0;
        if (inst->op_count == 4) {
            if (inst->ops[3].kind != EA_AN) { diag_error(&a->diag, loc, "ptest 4th operand must be An"); return false; }
            a_bit = 1;
            an = inst->ops[3].reg;
        }
        m68k_put_be16(dst, (uint16_t)(0xF000 | m68k_ea_bits(&inst->ops[1])));
        m68k_put_be16(dst ? dst + 2 : NULL,
                      (uint16_t)(0x8000 | ((lv.val & 7) << 10) | (is_read ? 0x0200 : 0) | (a_bit << 8) | (an << 5) | fc));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_PMOVE:
    case M68K_OP_PMOVEFD: {
        bool to_mem = (inst->ops[0].kind == EA_PMMU_REG);
        const M68kOperand *preg = to_mem ? &inst->ops[0] : &inst->ops[1];
        const M68kOperand *ea   = to_mem ? &inst->ops[1] : &inst->ops[0];
        if (preg->kind != EA_PMMU_REG) {
            diag_error(&a->diag, loc, "pmove requires PMMU register (tc, srp, crp, tt0, tt1, mmusr)");
            return false;
        }
        uint16_t fd = (inst->op == M68K_OP_PMOVEFD) ? 0x0100 : 0;
        uint16_t rw = to_mem ? 0x0200 : 0;
        m68k_put_be16(dst, (uint16_t)(0xF000 | m68k_ea_bits(ea)));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(preg->ctrl_reg_id | rw | fd));
        return m68k_emit_ea_ext(a, sec, loc, ea, M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_PLOADR:
    case M68K_OP_PLOADW: {
        uint8_t fc = 0;
        if (!encode_pmmu_fc(a, sec, loc, &inst->ops[0], pc, &fc)) return false;
        uint16_t rw = (inst->op == M68K_OP_PLOADR) ? 0x0200 : 0;
        m68k_put_be16(dst, (uint16_t)(0xF000 | m68k_ea_bits(&inst->ops[1])));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x2000 | rw | fc));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_PSAVE:
        m68k_put_be16(dst, (uint16_t)(0xF100 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_PRESTORE:
        m68k_put_be16(dst, (uint16_t)(0xF140 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_PBCC: {
        ExprVal ev;
        if (inst->op_count != 1 || !inst->ops[0].expr || !expr_eval(inst->ops[0].expr, sec, pc + 2, &ev)) {
            diag_error(&a->diag, loc, "undefined pbcc target");
            return false;
        }
        int64_t disp = (ev.kind == VAL_RELOC && ev.sec == sec)
                     ? ((ev.sym->value + ev.val) - (int64_t)(pc + 2))
                     : (ev.val - (int64_t)(pc + 2));
        if (inst->branch_width == 4) {
            m68k_put_be16(dst, (uint16_t)(0xF0C0 | (inst->cc & 15)));
            m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)(int32_t)disp);
        } else {
            m68k_put_be16(dst, (uint16_t)(0xF080 | (inst->cc & 15)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)disp);
        }
        return true;
    }

    case M68K_OP_LPSTOP: {
        ExprVal ev;
        if (inst->op_count != 1 || inst->ops[0].kind != EA_IMM ||
            !expr_eval(inst->ops[0].expr, sec, pc + 4, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "lpstop requires #imm16");
            return false;
        }
        m68k_put_be16(dst, 0xF800);
        m68k_put_be16(dst ? dst + 2 : NULL, 0x01C0);
        m68k_put_be16(dst ? dst + 4 : NULL, (uint16_t)ev.val);
        return true;
    }

    case M68K_OP_FNOP:
        m68k_put_be16(dst, 0xF280);
        m68k_put_be16(dst ? dst + 2 : NULL, 0x0000);
        return true;

    case M68K_OP_FSAVE:
        m68k_put_be16(dst, (uint16_t)(0xF300 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_FRESTORE:
        m68k_put_be16(dst, (uint16_t)(0xF340 | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_FSCC:
        m68k_put_be16(dst, (uint16_t)(0xF240 | m68k_ea_bits(&inst->ops[0])));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(inst->cc & 0x3F));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_BYTE, pc + 4, dst ? dst + 4 : NULL, &w);

    case M68K_OP_FDBCC: {
        ExprVal ev;
        if (inst->op_count != 2 || inst->ops[0].kind != EA_DN || !inst->ops[1].expr ||
            !expr_eval(inst->ops[1].expr, sec, pc + 4, &ev)) {
            diag_error(&a->diag, loc, "fdbcc requires Dn,label");
            return false;
        }
        int64_t disp = (ev.kind == VAL_RELOC && ev.sec == sec)
                     ? ((ev.sym->value + ev.val) - (int64_t)(pc + 4))
                     : (ev.val - (int64_t)(pc + 4));
        m68k_put_be16(dst, (uint16_t)(0xF248 | inst->ops[0].reg));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(inst->cc & 0x3F));
        m68k_put_be16(dst ? dst + 4 : NULL, (uint16_t)(int16_t)disp);
        return true;
    }

    case M68K_OP_FBCC: {
        ExprVal ev;
        if (inst->op_count != 1 || !inst->ops[0].expr || !expr_eval(inst->ops[0].expr, sec, pc + 2, &ev)) {
            diag_error(&a->diag, loc, "undefined fbcc branch target");
            return false;
        }
        int64_t disp = (ev.kind == VAL_RELOC && ev.sec == sec)
                     ? ((ev.sym->value + ev.val) - (int64_t)(pc + 2))
                     : (ev.val - (int64_t)(pc + 2));
        if (inst->branch_width == 4) {
            m68k_put_be16(dst, (uint16_t)(0xF2C0 | (inst->cc & 0x3F)));
            m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)(int32_t)disp);
        } else {
            m68k_put_be16(dst, (uint16_t)(0xF280 | (inst->cc & 0x3F)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)disp);
        }
        return true;
    }

    case M68K_OP_FMOVECR: {
        ExprVal ev;
        if (inst->op_count != 2 || inst->ops[0].kind != EA_IMM || inst->ops[1].kind != EA_FPN ||
            !expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST) {
            diag_error(&a->diag, loc, "fmovecr requires #ccc,FPn");
            return false;
        }
        m68k_put_be16(dst, 0xF200);
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x5C00 | (inst->ops[1].reg << 7) | (ev.val & 0x7F)));
        return true;
    }

    case M68K_OP_FMOVEM: {
        /* Control register list: fmovem.l fpcr/fpsr/fpiar,<ea> or <ea>,fpcr/fpsr/fpiar */
        if (inst->ops[0].kind == EA_FPCTRL || inst->ops[1].kind == EA_FPCTRL) {
            bool to_mem = (inst->ops[0].kind == EA_FPCTRL);
            uint8_t cmask = to_mem ? inst->ops[0].reg : inst->ops[1].reg;
            const M68kOperand *ea = to_mem ? &inst->ops[1] : &inst->ops[0];
            m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(ea)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x8000 | (to_mem ? 0x2000 : 0) | ((uint16_t)cmask << 10)));
            return m68k_emit_ea_ext(a, sec, loc, ea, M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        /* FP data register list: fmovem.x list,<ea> or <ea>,list */
        bool to_mem = false;
        uint8_t mask = 0;
        const M68kOperand *ea = NULL;
        if (inst->ops[0].kind == EA_FPREGLIST) { mask = (uint8_t)inst->ops[0].reglist_mask; ea = &inst->ops[1]; to_mem = true; }
        else if (inst->ops[1].kind == EA_FPREGLIST) { mask = (uint8_t)inst->ops[1].reglist_mask; ea = &inst->ops[0]; to_mem = false; }
        else if (inst->ops[0].kind == EA_FPN) { mask = (uint8_t)(1u << inst->ops[0].reg); ea = &inst->ops[1]; to_mem = true; }
        else if (inst->ops[1].kind == EA_FPN) { mask = (uint8_t)(1u << inst->ops[1].reg); ea = &inst->ops[0]; to_mem = false; }
        else { diag_error(&a->diag, loc, "invalid operands for fmovem"); return false; }

        uint16_t mode = 2; /* postinc / control static */
        if (to_mem && ea->kind == EA_PREDEC) {
            mode = 0; /* predec static: bit 0=fp0..bit 7=fp7 */
        } else {
            mask = reverse_mask8(mask); /* postinc/ctrl: bit 7=fp0..bit 0=fp7 */
        }
        m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(ea)));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0xC000 | (to_mem ? 0x2000 : 0) | (mode << 11) | mask));
        return m68k_emit_ea_ext(a, sec, loc, ea, M68K_SZ_EXT, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_FGEN: {
        uint8_t opmode = inst->cc;
        /* fmove.l <ea>,fpcr|fpsr|fpiar or fpcr|fpsr|fpiar,<ea> */
        if (opmode == 0x00 && inst->op_count == 2 &&
            (inst->ops[0].kind == EA_FPCTRL || inst->ops[1].kind == EA_FPCTRL)) {
            bool to_mem = (inst->ops[0].kind == EA_FPCTRL);
            uint8_t cmask = to_mem ? inst->ops[0].reg : inst->ops[1].reg;
            const M68kOperand *ea = to_mem ? &inst->ops[1] : &inst->ops[0];
            m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(ea)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x8000 | (to_mem ? 0x2000 : 0) | ((uint16_t)cmask << 10)));
            return m68k_emit_ea_ext(a, sec, loc, ea, M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        /* Monadic: ftst / fabs fp0 / fneg fp0 / fsqrt fp0 */
        if (inst->op_count == 1) {
            if (inst->ops[0].kind == EA_FPN) {
                uint8_t dst_fp = (opmode == 0x3A) ? 0 : inst->ops[0].reg;
                m68k_put_be16(dst, 0xF200);
                m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)((inst->ops[0].reg << 10) | (dst_fp << 7) | opmode));
                return true;
            }
            uint8_t fmt = fpu_fmt_code(inst->size);
            m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(&inst->ops[0])));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x4000 | (fmt << 10) | opmode));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        /* Register-to-register: f<op>.x FPm,FPn */
        if (inst->ops[0].kind == EA_FPN && inst->ops[1].kind == EA_FPN) {
            m68k_put_be16(dst, 0xF200);
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)((inst->ops[0].reg << 10) | (inst->ops[1].reg << 7) | opmode));
            return true;
        }

        /* Register-to-memory: fmove.<fmt> FPn,<ea> */
        if (inst->ops[0].kind == EA_FPN && opmode == 0x00) {
            uint8_t fmt = fpu_fmt_code(inst->size);
            m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(&inst->ops[1])));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x6000 | (fmt << 10) | (inst->ops[0].reg << 7)));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        /* Memory/imm-to-register: f<op>.<fmt> <ea>,FPn */
        if (inst->ops[1].kind == EA_FPN) {
            uint8_t fmt = fpu_fmt_code(inst->size);
            m68k_put_be16(dst, (uint16_t)(0xF200 | m68k_ea_bits(&inst->ops[0])));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(0x4000 | (fmt << 10) | (inst->ops[1].reg << 7) | opmode));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        diag_error(&a->diag, loc, "invalid operands for FPU instruction");
        return false;
    }

    case M68K_OP_ADD:
    case M68K_OP_SUB:
    case M68K_OP_AND:
    case M68K_OP_OR: {
        uint16_t base_op = (inst->op == M68K_OP_ADD) ? 0xD000
                         : (inst->op == M68K_OP_SUB) ? 0x9000
                         : (inst->op == M68K_OP_AND) ? 0xC000 : 0x8000;
        if (inst->ops[1].kind == EA_DN) {
            uint16_t opw = (uint16_t)(base_op | (inst->ops[1].reg << 9) | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[0]));
            m68k_put_be16(dst, opw);
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
        } else if (inst->ops[0].kind == EA_DN) {
            uint16_t opw = (uint16_t)(base_op | (inst->ops[0].reg << 9) | 0x0100 | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[1]));
            m68k_put_be16(dst, opw);
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        diag_error(&a->diag, loc, "invalid operands for arithmetic/logic instruction");
        return false;
    }

    case M68K_OP_EOR:
        m68k_put_be16(dst, (uint16_t)(0xB100 | (inst->ops[0].reg << 9) | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[1])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_CMP:
        m68k_put_be16(dst, (uint16_t)(0xB000 | (inst->ops[1].reg << 9) | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);

    case M68K_OP_ADDA:
    case M68K_OP_SUBA:
    case M68K_OP_CMPA: {
        uint16_t base_op = (inst->op == M68K_OP_ADDA) ? 0xD000
                         : (inst->op == M68K_OP_SUBA) ? 0x9000 : 0xB000;
        uint16_t opmode = (inst->size == M68K_SZ_LONG) ? 0x01C0 : 0x00C0;
        m68k_put_be16(dst, (uint16_t)(base_op | (inst->ops[1].reg << 9) | opmode | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_ADDI:
    case M68K_OP_SUBI:
    case M68K_OP_CMPI:
    case M68K_OP_ANDI:
    case M68K_OP_ORI:
    case M68K_OP_EORI: {
        uint16_t base_op = (inst->op == M68K_OP_ORI)  ? 0x0000
                         : (inst->op == M68K_OP_ANDI) ? 0x0200
                         : (inst->op == M68K_OP_SUBI) ? 0x0400
                         : (inst->op == M68K_OP_ADDI) ? 0x0600
                         : (inst->op == M68K_OP_EORI) ? 0x0A00 : 0x0C00;
        if (inst->ops[1].kind == EA_CCR) {
            m68k_put_be16(dst, (uint16_t)(base_op | 0x003C));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_BYTE, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        if (inst->ops[1].kind == EA_SR) {
            m68k_put_be16(dst, (uint16_t)(base_op | 0x007C));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        m68k_put_be16(dst, (uint16_t)(base_op | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[1])));
        uint32_t off = 2;
        if (!m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], inst->size, pc + off, dst ? dst + off : NULL, &w)) return false;
        off += w;
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + off, dst ? dst + off : NULL, &w);
    }

    case M68K_OP_ADDQ:
    case M68K_OP_SUBQ: {
        ExprVal ev;
        if (inst->ops[0].kind != EA_IMM || !expr_eval(inst->ops[0].expr, sec, pc, &ev) ||
            ev.kind != VAL_CONST || ev.val < 1 || ev.val > 8) {
            diag_error(&a->diag, loc, "addq/subq immediate must be 1..8");
            return false;
        }
        uint16_t q = (uint16_t)(ev.val & 7);
        uint16_t base_op = (inst->op == M68K_OP_ADDQ) ? 0x5000 : 0x5100;
        m68k_put_be16(dst, (uint16_t)(base_op | (q << 9) | (size_bits_2(inst->size) << 6) | m68k_ea_bits(&inst->ops[1])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], inst->size, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_MULU:
    case M68K_OP_MULS:
    case M68K_OP_DIVU:
    case M68K_OP_DIVS:
    case M68K_OP_DIVUL:
    case M68K_OP_DIVSL: {
        bool is_long = (inst->size == M68K_SZ_LONG || inst->op == M68K_OP_DIVUL ||
                        inst->op == M68K_OP_DIVSL || inst->ops[1].kind == EA_REGPAIR);
        if (is_long) {
            bool is_div = (inst->op == M68K_OP_DIVU || inst->op == M68K_OP_DIVS ||
                           inst->op == M68K_OP_DIVUL || inst->op == M68K_OP_DIVSL);
            bool is_signed = (inst->op == M68K_OP_MULS || inst->op == M68K_OP_DIVS || inst->op == M68K_OP_DIVSL);
            bool is_quad = false;
            uint8_t dl = 0, dh = 0;

            if (inst->ops[1].kind == EA_REGPAIR) {
                dh = inst->ops[1].reg;
                dl = inst->ops[1].reg2;
                is_quad = (inst->op != M68K_OP_DIVUL && inst->op != M68K_OP_DIVSL);
            } else {
                dl = inst->ops[1].reg;
                dh = dl;
                is_quad = false;
            }

            m68k_put_be16(dst, (uint16_t)((is_div ? 0x4C40 : 0x4C00) | m68k_ea_bits(&inst->ops[0])));
            uint16_t ext = (uint16_t)((dl << 12) | (is_signed ? 0x0800 : 0) | (is_quad ? 0x0400 : 0) | dh);
            m68k_put_be16(dst ? dst + 2 : NULL, ext);
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
        }

        uint16_t base_op = (inst->op == M68K_OP_MULU) ? 0xC0C0
                         : (inst->op == M68K_OP_MULS) ? 0xC1C0
                         : (inst->op == M68K_OP_DIVU) ? 0x80C0 : 0x81C0;
        m68k_put_be16(dst, (uint16_t)(base_op | (inst->ops[1].reg << 9) | m68k_ea_bits(&inst->ops[0])));
        return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
    }

    case M68K_OP_BFTST:
    case M68K_OP_BFEXTU:
    case M68K_OP_BFCHG:
    case M68K_OP_BFEXTS:
    case M68K_OP_BFCLR:
    case M68K_OP_BFFFO:
    case M68K_OP_BFSET:
    case M68K_OP_BFINS: {
        uint16_t base_op = (uint16_t)(0xE8C0 + ((inst->op - M68K_OP_BFTST) << 8));
        const M68kOperand *ea = (inst->op == M68K_OP_BFINS) ? &inst->ops[1] : &inst->ops[0];
        uint8_t dn = 0;
        if (inst->op == M68K_OP_BFINS) dn = inst->ops[0].reg;
        else if (inst->op == M68K_OP_BFEXTU || inst->op == M68K_OP_BFEXTS || inst->op == M68K_OP_BFFFO) dn = inst->ops[1].reg;

        if (!ea->bf.present) {
            diag_error(&a->diag, loc, "bitfield instruction requires {offset:width}");
            return false;
        }
        uint16_t off_bits = 0, wid_bits = 0;
        if (ea->bf.off_is_reg) {
            off_bits = (uint16_t)(0x0800 | ((ea->bf.off_reg & 7) << 6));
        } else {
            ExprVal ev;
            if (!expr_eval(ea->bf.off_expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 0 || ev.val > 31) {
                diag_error(&a->diag, loc, "bitfield offset must be 0..31");
                return false;
            }
            off_bits = (uint16_t)((ev.val & 31) << 6);
        }
        if (ea->bf.wid_is_reg) {
            wid_bits = (uint16_t)(0x0020 | (ea->bf.wid_reg & 7));
        } else {
            ExprVal ev;
            if (!expr_eval(ea->bf.wid_expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 1 || ev.val > 32) {
                diag_error(&a->diag, loc, "bitfield width must be 1..32");
                return false;
            }
            wid_bits = (uint16_t)(ev.val & 31); /* 32 -> 0 */
        }

        m68k_put_be16(dst, (uint16_t)(base_op | m68k_ea_bits(ea)));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)((dn << 12) | off_bits | wid_bits));
        return m68k_emit_ea_ext(a, sec, loc, ea, M68K_SZ_LONG, pc + 4, dst ? dst + 4 : NULL, &w);
    }

    case M68K_OP_ASL:
    case M68K_OP_ASR:
    case M68K_OP_LSL:
    case M68K_OP_LSR:
    case M68K_OP_ROXL:
    case M68K_OP_ROXR:
    case M68K_OP_ROL:
    case M68K_OP_ROR: {
        uint16_t dr = (inst->op == M68K_OP_ASL || inst->op == M68K_OP_LSL ||
                       inst->op == M68K_OP_ROXL || inst->op == M68K_OP_ROL) ? 1 : 0;
        uint16_t type = (inst->op == M68K_OP_ASL || inst->op == M68K_OP_ASR) ? 0
                      : (inst->op == M68K_OP_LSL || inst->op == M68K_OP_LSR) ? 1
                      : (inst->op == M68K_OP_ROXL || inst->op == M68K_OP_ROXR) ? 2 : 3;
        if (inst->op_count == 1) {
            m68k_put_be16(dst, (uint16_t)(0xE0C0 | (type << 9) | (dr << 8) | m68k_ea_bits(&inst->ops[0])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[0], M68K_SZ_WORD, pc + 2, dst ? dst + 2 : NULL, &w);
        }
        uint16_t cnt_reg = 0, ir = 0;
        if (inst->ops[0].kind == EA_DN) {
            cnt_reg = inst->ops[0].reg;
            ir = 1;
        } else if (inst->ops[0].kind == EA_IMM) {
            ExprVal ev;
            if (!expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST || ev.val < 1 || ev.val > 8) {
                diag_error(&a->diag, loc, "shift count must be 1..8");
                return false;
            }
            cnt_reg = (uint16_t)(ev.val & 7);
            ir = 0;
        } else {
            diag_error(&a->diag, loc, "invalid shift count operand");
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0xE000 | (cnt_reg << 9) | (dr << 8) |
                                      (size_bits_2(inst->size) << 6) | (ir << 5) | (type << 3) | inst->ops[1].reg));
        return true;
    }

    case M68K_OP_BTST:
    case M68K_OP_BCHG:
    case M68K_OP_BCLR:
    case M68K_OP_BSET: {
        uint16_t bop = (inst->op == M68K_OP_BTST) ? 0
                     : (inst->op == M68K_OP_BCHG) ? 1
                     : (inst->op == M68K_OP_BCLR) ? 2 : 3;
        if (inst->ops[0].kind == EA_DN) {
            m68k_put_be16(dst, (uint16_t)(0x0100 | (inst->ops[0].reg << 9) | (bop << 6) | m68k_ea_bits(&inst->ops[1])));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_BYTE, pc + 2, dst ? dst + 2 : NULL, &w);
        } else if (inst->ops[0].kind == EA_IMM) {
            ExprVal ev;
            if (!expr_eval(inst->ops[0].expr, sec, pc, &ev) || ev.kind != VAL_CONST) {
                diag_error(&a->diag, loc, "bit number must be constant");
                return false;
            }
            m68k_put_be16(dst, (uint16_t)(0x0800 | (bop << 6) | m68k_ea_bits(&inst->ops[1])));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(ev.val & 0xFF));
            return m68k_emit_ea_ext(a, sec, loc, &inst->ops[1], M68K_SZ_BYTE, pc + 4, dst ? dst + 4 : NULL, &w);
        }
        diag_error(&a->diag, loc, "invalid bit-op operands");
        return false;
    }

    case M68K_OP_BCC: {
        ExprVal ev;
        if (inst->op_count != 1 || !inst->ops[0].expr || !expr_eval(inst->ops[0].expr, sec, pc + 2, &ev)) {
            diag_error(&a->diag, loc, "undefined branch target");
            return false;
        }
        int64_t disp = 0;
        if (ev.kind == VAL_RELOC && ev.sec == sec) {
            disp = (ev.sym->value + ev.val) - (int64_t)(pc + 2);
        } else if (ev.kind == VAL_CONST) {
            disp = ev.val - (int64_t)(pc + 2);
        } else if (ev.kind == VAL_RELOC && ev.sym->kind == SYM_EXTERN) {
            if (inst->branch_width == 2) {
                m68k_put_be16(dst, (uint16_t)(0x6000 | (inst->cc << 8)));
                m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)ev.val);
                section_add_reloc(sec, pc + 2, RELOC_PCREL16, ev.sym, ev.val);
                return true;
            }
            if (inst->branch_width == 4) {
                m68k_put_be16(dst, (uint16_t)(0x60FF | (inst->cc << 8)));
                m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)(int32_t)ev.val);
                section_add_reloc(sec, pc + 2, RELOC_PCREL32, ev.sym, ev.val);
                return true;
            }
            diag_error(&a->diag, loc, "external branch requires word or long displacement");
            return false;
        } else {
            diag_error(&a->diag, loc, "invalid branch target across sections");
            return false;
        }

        if (inst->branch_width == 1) {
            if (disp == 0 || disp < -128 || disp > 127) {
                diag_error(&a->diag, loc, "short branch displacement out of range (%lld)", (long long)disp);
                return false;
            }
            m68k_put_be16(dst, (uint16_t)(0x6000 | (inst->cc << 8) | ((uint8_t)(int8_t)disp)));
            return true;
        } else if (inst->branch_width == 2) {
            if (disp < -32768 || disp > 32767) {
                diag_error(&a->diag, loc, "word branch displacement out of range (%lld)", (long long)disp);
                return false;
            }
            m68k_put_be16(dst, (uint16_t)(0x6000 | (inst->cc << 8)));
            m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)disp);
            return true;
        } else {
            m68k_put_be16(dst, (uint16_t)(0x60FF | (inst->cc << 8)));
            m68k_put_be32(dst ? dst + 2 : NULL, (uint32_t)(int32_t)disp);
            return true;
        }
    }

    case M68K_OP_DBCC: {
        ExprVal ev;
        if (inst->op_count != 2 || inst->ops[0].kind != EA_DN || !inst->ops[1].expr ||
            !expr_eval(inst->ops[1].expr, sec, pc + 2, &ev)) {
            diag_error(&a->diag, loc, "dbcc requires Dn,label");
            return false;
        }
        int64_t disp = (ev.kind == VAL_RELOC && ev.sec == sec)
                     ? ((ev.sym->value + ev.val) - (int64_t)(pc + 2))
                     : (ev.val - (int64_t)(pc + 2));
        if (disp < -32768 || disp > 32767) {
            diag_error(&a->diag, loc, "dbcc displacement out of range (%lld)", (long long)disp);
            return false;
        }
        m68k_put_be16(dst, (uint16_t)(0x50C8 | (inst->cc << 8) | inst->ops[0].reg));
        m68k_put_be16(dst ? dst + 2 : NULL, (uint16_t)(int16_t)disp);
        return true;
    }

    default:
        diag_error(&a->diag, loc, "unimplemented instruction emission");
        return false;
    }
}

const CpuBackend cpu_m68k_backend = {
    .name = "m68k",
    .big_endian = true,
    .init = m68k_init,
    .parse_inst = m68k_parse_inst,
    .relax_inst = m68k_relax_inst,
    .emit_inst = m68k_emit_inst
};
