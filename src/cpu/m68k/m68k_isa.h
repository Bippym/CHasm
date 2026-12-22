#ifndef CHASM_M68K_ISA_H
#define CHASM_M68K_ISA_H

#include "../../core/ir.h"
#include <stdbool.h>
#include <stdint.h>

enum M68kCpuFlags {
    M68K_CPU_68000 = 1u << 0,
    M68K_CPU_68010 = 1u << 1,
    M68K_CPU_68020 = 1u << 2,
    M68K_CPU_68030 = 1u << 3,
    M68K_CPU_68040 = 1u << 4,
    M68K_CPU_68060 = 1u << 5
};

typedef enum M68kSize {
    M68K_SZ_NONE = 0,
    M68K_SZ_BYTE,
    M68K_SZ_WORD,
    M68K_SZ_LONG,
    M68K_SZ_SHORT,  /* .s for branches, or single-precision float for FPU */
    M68K_SZ_DOUBLE, /* .d double-precision float (64-bit) */
    M68K_SZ_EXT,    /* .x extended-precision float (96-bit) */
    M68K_SZ_PACKED  /* .p packed decimal float (96-bit) */
} M68kSize;

typedef enum M68kEaKind {
    EA_NONE = 0,
    EA_DN,          /* d0..d7 */
    EA_AN,          /* a0..a7 / sp */
    EA_IND,         /* (An) */
    EA_POSTINC,     /* (An)+ */
    EA_PREDEC,      /* -(An) */
    EA_DISP16,      /* d16(An) or (d16,An) */
    EA_INDEX,       /* d8(An,Xn.w/l*scale) or 68020 full ext */
    EA_ABS_W,       /* expr.w */
    EA_ABS_L,       /* expr.l or expr */
    EA_PC_DISP16,   /* d16(pc) or (d16,pc) */
    EA_PC_INDEX,    /* d8(pc,Xn.w/l*scale) or 68020 full ext */
    EA_IMM,         /* #expr */
    EA_CCR,         /* ccr */
    EA_SR,          /* sr */
    EA_USP,         /* usp */
    EA_CTRL_REG,    /* 68010-68060 control register (vbr, cacr, tc, urp, srp, pcr, buscr, ...) */
    EA_CACHE,       /* 68040/060 cache specifier (nc=0, dc=1, ic=2, bc=3) */
    EA_FPN,         /* FPU data register fp0..fp7 */
    EA_FPCTRL,      /* FPU control register(s) mask: fpcr=4, fpsr=2, fpiar=1 */
    EA_FPREGLIST,   /* FPU register list fp0-fp7 (bit 0=fp0..bit 7=fp7) */
    EA_FPIMM,       /* Floating-point immediate literal #1.5, #-3.14 */
    EA_PMMU_REG,    /* 68030/68851 PMMU register: tc, srp, crp, tt0, tt1, mmusr/psr */
    EA_REGLIST,     /* d0-d7/a0-a6 */
    EA_REGPAIR      /* Dh:Dl or Dr:Dq for 68020+ 32-bit mul/div */
} M68kEaKind;

typedef struct M68kBitfield {
    bool present;
    bool off_is_reg;
    uint8_t off_reg;
    Expr *off_expr;
    bool wid_is_reg;
    uint8_t wid_reg;
    Expr *wid_expr;
} M68kBitfield;

typedef struct M68kOperand {
    M68kEaKind kind;
    uint8_t reg;            /* 0..7 for Dn/An, or reg1 for EA_REGPAIR */
    uint8_t reg2;           /* reg2 for EA_REGPAIR (Dl/Dq) */
    uint16_t ctrl_reg_id;   /* 12-bit control register code for MOVEC */
    uint8_t idx_reg;        /* 0..7 for index reg */
    bool idx_is_addr;       /* true if index reg is An */
    bool idx_long;          /* true if .l, false if .w */
    uint8_t idx_scale;      /* 0=1, 1=2, 2=4, 3=8 (68020) */
    Expr *expr;             /* Immediate, base displacement, or absolute address */
    double fp_imm;          /* Floating-point immediate value (for EA_FPIMM) */
    uint16_t reglist_mask;  /* Standard order: bit 0=D0..7=D7, 8=A0..15=A7 */

    /* 68020 full extension word fields */
    bool full_ext;          /* Force 68020 full extension word */
    bool base_suppress;     /* BS=1 (ZAn / ZPC / no base reg) */
    bool idx_suppress;      /* IS=1 (no index reg) */
    uint8_t bd_size;        /* 0=auto, 1=null, 2=word, 3=long */
    bool mem_indirect;      /* ([...]) memory indirect */
    bool post_indexed;      /* true=([bd,An],Xn,od), false=([bd,An,Xn],od) */
    Expr *outer_disp;       /* Outer displacement for memory indirect */
    uint8_t od_size;        /* 0=auto, 1=null, 2=word, 3=long */

    /* 68020 bitfield {offset:width} attached to operand */
    M68kBitfield bf;
} M68kOperand;

typedef enum M68kOpcode {
    M68K_OP_INVALID = 0,
    /* Data movement */
    M68K_OP_MOVE,
    M68K_OP_MOVEA,
    M68K_OP_MOVEQ,
    M68K_OP_MOVEM,
    M68K_OP_MOVEP,
    M68K_OP_MOVEC,
    M68K_OP_MOVES,
    M68K_OP_LEA,
    M68K_OP_PEA,
    M68K_OP_EXG,
    M68K_OP_SWAP,
    M68K_OP_CLR,
    M68K_OP_EXT,
    M68K_OP_EXTB,
    /* Arithmetic */
    M68K_OP_ADD,
    M68K_OP_ADDA,
    M68K_OP_ADDI,
    M68K_OP_ADDQ,
    M68K_OP_ADDX,
    M68K_OP_SUB,
    M68K_OP_SUBA,
    M68K_OP_SUBI,
    M68K_OP_SUBQ,
    M68K_OP_SUBX,
    M68K_OP_CMP,
    M68K_OP_CMPA,
    M68K_OP_CMPI,
    M68K_OP_CMPM,
    M68K_OP_TST,
    M68K_OP_NEG,
    M68K_OP_NEGX,
    M68K_OP_ABCD,
    M68K_OP_SBCD,
    M68K_OP_NBCD,
    M68K_OP_MULU,
    M68K_OP_MULS,
    M68K_OP_DIVU,
    M68K_OP_DIVS,
    M68K_OP_DIVUL,
    M68K_OP_DIVSL,
    /* Logic */
    M68K_OP_AND,
    M68K_OP_ANDI,
    M68K_OP_OR,
    M68K_OP_ORI,
    M68K_OP_EOR,
    M68K_OP_EORI,
    M68K_OP_NOT,
    /* Shifts / rotates */
    M68K_OP_ASL,
    M68K_OP_ASR,
    M68K_OP_LSL,
    M68K_OP_LSR,
    M68K_OP_ROXL,
    M68K_OP_ROXR,
    M68K_OP_ROL,
    M68K_OP_ROR,
    /* Bit manipulation */
    M68K_OP_BTST,
    M68K_OP_BCHG,
    M68K_OP_BCLR,
    M68K_OP_BSET,
    /* 68020 Bitfield manipulation */
    M68K_OP_BFTST,
    M68K_OP_BFEXTU,
    M68K_OP_BFCHG,
    M68K_OP_BFEXTS,
    M68K_OP_BFCLR,
    M68K_OP_BFFFO,
    M68K_OP_BFSET,
    M68K_OP_BFINS,
    /* Branches & jumps */
    M68K_OP_BCC,    /* bra(0), bsr(1), bhi(2)..ble(15) in cc field */
    M68K_OP_DBCC,   /* dbra/dbf(1), dbt(0), dbeq(7).. in cc field */
    M68K_OP_SCC,    /* st(0), sf(1), seq(7).. in cc field */
    M68K_OP_TRAPCC, /* 68020 trapt..traple in cc field */
    M68K_OP_JMP,
    M68K_OP_JSR,
    M68K_OP_RTS,
    M68K_OP_RTE,
    M68K_OP_RTR,
    M68K_OP_RTD,
    M68K_OP_NOP,
    M68K_OP_RESET,
    M68K_OP_STOP,
    M68K_OP_TRAP,
    M68K_OP_TRAPV,
    M68K_OP_ILLEGAL,
    M68K_OP_CHK,
    M68K_OP_TAS,
    M68K_OP_BKPT,
    M68K_OP_CAS,
    M68K_OP_CMP2,
    M68K_OP_CHK2,
    M68K_OP_PACK,
    M68K_OP_UNPK,
    M68K_OP_LINK,
    M68K_OP_UNLK,
    /* 68040 / 68060 Cache, Burst, MMU & System */
    M68K_OP_CINVL,
    M68K_OP_CINVP,
    M68K_OP_CINVA,
    M68K_OP_CPUSHL,
    M68K_OP_CPUSHP,
    M68K_OP_CPUSHA,
    M68K_OP_MOVE16,
    M68K_OP_PFLUSHN,
    M68K_OP_PFLUSH,
    M68K_OP_PFLUSHAN,
    M68K_OP_PFLUSHA,
    M68K_OP_PTESTW,
    M68K_OP_PTESTR,
    M68K_OP_PLPAW,
    M68K_OP_PLPAR,
    M68K_OP_LPSTOP,
    /* 68881 / 68882 / 68040 / 68060 FPU */
    M68K_OP_FGEN,   /* General FPU op: opmode in inst->cc (fmove, fadd, fsub, fmul, fdiv, fsqrt, ...) */
    M68K_OP_FMOVECR,
    M68K_OP_FMOVEM,
    M68K_OP_FBCC,   /* fbeq..fbngt in inst->cc (0..31) */
    M68K_OP_FSCC,
    M68K_OP_FDBCC,
    M68K_OP_FNOP,
    M68K_OP_FSAVE,
    M68K_OP_FRESTORE,
    /* 68851 / 68030 PMMU */
    M68K_OP_PMOVE,
    M68K_OP_PMOVEFD,
    M68K_OP_PLOADR,
    M68K_OP_PLOADW,
    M68K_OP_PSAVE,
    M68K_OP_PRESTORE,
    M68K_OP_PBCC
} M68kOpcode;

typedef enum M68kPeephole {
    M68K_PEEP_NONE = 0,
    M68K_PEEP_MOVEQ_SWAP,   /* move.l #(imm8<<16),Dn -> moveq #imm8,Dn ; swap Dn */
    M68K_PEEP_MOVEQ_ADDW    /* move.l #(128..254 even),Dn -> moveq #n/2,Dn ; add.w Dn,Dn */
} M68kPeephole;

typedef struct M68kInst {
    M68kOpcode op;
    M68kSize size;
    uint8_t cc;             /* Condition code 0..15 for Bcc/DBcc/Scc/TRAPcc */
    uint8_t branch_width;   /* Resolved branch displacement width: 1 (.s), 2 (.w), 4 (.l) */
    uint8_t peephole;       /* M68kPeephole optimization tag */
    int8_t peep_imm;        /* Immediate for peephole sequence */
    bool opt_pcrel;         /* True if EA_ABS_L was promoted to EA_PC_DISP16 */
    uint8_t op_count;
    M68kOperand ops[4];     /* Up to 4 operands (68030 PTESTR/PTESTW) */
} M68kInst;

enum M68kParseFlags {
    M68K_PARSE_REGLIST   = 1u << 0,
    M68K_PARSE_CACHE     = 1u << 1,
    M68K_PARSE_FPREGLIST = 1u << 2,
    M68K_PARSE_FPIMM     = 1u << 3,
    M68K_PARSE_PMMUREG   = 1u << 4
};

/* EA parsing & encoding (m68k_ea.c) */
bool m68k_parse_operand(Assembly *a, const char *text, SourceLoc loc, uint32_t parse_flags, M68kOperand *out);
uint8_t m68k_ea_bits(const M68kOperand *op);
uint32_t m68k_ea_ext_size(const M68kOperand *op, M68kSize imm_size, const Section *sec, uint32_t ext_pc);
bool m68k_emit_ea_ext(Assembly *a, Section *sec, SourceLoc loc, const M68kOperand *op,
                      M68kSize imm_size, uint32_t ext_pc, uint8_t *dst, uint32_t *written_out);

/* Helpers */
void m68k_put_be16(uint8_t *dst, uint16_t val);
void m68k_put_be32(uint8_t *dst, uint32_t val);

#endif /* CHASM_M68K_ISA_H */
