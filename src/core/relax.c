#include "relax.h"
#include "../cpu/cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void write_be(uint8_t *dst, uint64_t val, uint8_t width) {
    if (width == 1) {
        dst[0] = (uint8_t)(val & 0xFF);
    } else if (width == 2) {
        dst[0] = (uint8_t)((val >> 8) & 0xFF);
        dst[1] = (uint8_t)(val & 0xFF);
    } else if (width == 4) {
        dst[0] = (uint8_t)((val >> 24) & 0xFF);
        dst[1] = (uint8_t)((val >> 16) & 0xFF);
        dst[2] = (uint8_t)((val >> 8) & 0xFF);
        dst[3] = (uint8_t)(val & 0xFF);
    }
}

static void write_le(uint8_t *dst, uint64_t val, uint8_t width) {
    for (uint8_t i = 0; i < width; ++i) {
        dst[i] = (uint8_t)((val >> (i * 8)) & 0xFF);
    }
}

static void write_val(uint8_t *dst, uint64_t val, uint8_t width, bool big_endian) {
    if (big_endian) write_be(dst, val, width);
    else write_le(dst, val, width);
}

static uint32_t calc_align_pad(uint32_t pc, uint32_t align, uint32_t offset) {
    if (align <= 1) return 0;
    uint32_t rem = pc % align;
    if (rem <= offset) {
        return offset - rem;
    }
    return align - rem + offset;
}

bool asm_layout_and_emit(Assembly *a) {
    const int MAX_PASSES = 32;
    const int LOCK_PASS = 16;

    /* Pass 0..N: layout & relax until fixed point */
    for (int pass = 0; pass < MAX_PASSES; ++pass) {
        bool changed = false;

        for (Section *sec = a->sections_head; sec; sec = sec->next) {
            uint32_t pc = 0;
            for (Atom *at = sec->head; at; at = at->next) {
                at->pc = pc;
                uint32_t old_size = at->size;
                uint32_t new_size = old_size;

                switch (at->kind) {
                case ATOM_LABEL:
                    at->u.label.sym->value = (int64_t)pc;
                    at->u.label.sym->section = sec;
                    at->u.label.sym->flags |= SYM_FLAG_DEFINED;
                    new_size = 0;
                    break;

                case ATOM_LINE:
                    new_size = 0;
                    break;

                case ATOM_DATA_EXPR:
                    new_size = at->u.data_expr.count * at->u.data_expr.width;
                    break;

                case ATOM_DATA_BYTES:
                    new_size = at->u.data_bytes.len;
                    break;

                case ATOM_SPACE: {
                    ExprVal cv;
                    if (expr_eval(at->u.space.count_expr, sec, pc, &cv) && cv.kind == VAL_CONST) {
                        if (cv.val < 0) {
                            diag_error(&a->diag, at->loc, "negative space count (%lld)", (long long)cv.val);
                            new_size = 0;
                        } else {
                            new_size = (uint32_t)cv.val * at->u.space.width;
                        }
                    } else if (pass > 0) {
                        diag_error(&a->diag, at->loc, "space count must be a constant expression");
                        return false;
                    }
                    break;
                }

                case ATOM_ALIGN:
                    new_size = calc_align_pad(pc, at->u.align.align, at->u.align.offset);
                    break;

                case ATOM_INST:
                    if (a->cpu && a->cpu->relax_inst) {
                        new_size = a->cpu->relax_inst(a, sec, at, pass >= LOCK_PASS);
                    }
                    break;
                }

                if (new_size != old_size) {
                    if (pass >= LOCK_PASS && new_size < old_size) {
                        /* Oscillation guard: do not shrink after LOCK_PASS */
                        at->locked = true;
                    } else {
                        at->size = new_size;
                        changed = true;
                    }
                }
                pc += at->size;
            }
            sec->size = pc;
        }

        if (!changed && pass > 0) {
            break;
        }
    }

    if (a->diag.error_count > 0) {
        return false;
    }

    /* Final emission pass */
    for (Section *sec = a->sections_head; sec; sec = sec->next) {
        if (sec->type != SEC_BSS && sec->size > 0) {
            sec->bytes = (uint8_t *)calloc(1, sec->size);
            if (!sec->bytes) {
                fprintf(stderr, "chasm: fatal: out of memory\n");
                exit(1);
            }
        }

        for (Atom *at = sec->head; at; at = at->next) {
            uint8_t *dst = sec->bytes ? (sec->bytes + at->pc) : NULL;

            switch (at->kind) {
            case ATOM_LABEL:
                break;

            case ATOM_LINE:
                if (a->opts.line_debug) {
                    section_add_line(sec, at->u.line_info.file, at->u.line_info.line, at->pc);
                }
                break;

            case ATOM_DATA_BYTES:
                if (dst && at->u.data_bytes.len > 0) {
                    memcpy(dst, at->u.data_bytes.bytes, at->u.data_bytes.len);
                }
                break;

            case ATOM_DATA_EXPR: {
                uint8_t w = at->u.data_expr.width;
                for (uint32_t i = 0; i < at->u.data_expr.count; ++i) {
                    uint32_t elem_pc = at->pc + i * w;
                    ExprVal ev;
                    if (!expr_eval(at->u.data_expr.items[i], sec, elem_pc, &ev)) {
                        diag_error(&a->diag, at->loc, "undefined symbol or invalid expression in data directive");
                        continue;
                    }
                    if (ev.kind == VAL_CONST) {
                        if (dst) write_val(dst + i * w, (uint64_t)ev.val, w, a->opts.big_endian);
                    } else if (ev.kind == VAL_RELOC) {
                        RelocType rt = (w == 4) ? RELOC_ABS32 : (w == 2 ? RELOC_ABS16 : RELOC_ABS8);
                        int64_t addend = ev.val;
                        uint64_t encoded = (uint64_t)addend;
                        if (ev.sym->kind == SYM_LABEL) {
                            encoded = (uint64_t)(ev.sym->value + addend);
                        }
                        if (dst) write_val(dst + i * w, encoded, w, a->opts.big_endian);
                        section_add_reloc(sec, elem_pc, rt, ev.sym, addend);
                    } else if (ev.kind == VAL_PC_REL) {
                        if (dst) write_val(dst + i * w, (uint64_t)ev.val, w, a->opts.big_endian);
                    }
                }
                break;
            }

            case ATOM_SPACE:
                if (dst && at->size > 0 && at->u.space.fill_expr) {
                    ExprVal fv;
                    if (!expr_eval(at->u.space.fill_expr, sec, at->pc, &fv) || fv.kind != VAL_CONST) {
                        diag_error(&a->diag, at->loc, "fill value must be a constant expression");
                        break;
                    }
                    uint8_t w = at->u.space.width;
                    uint32_t count = at->size / w;
                    for (uint32_t i = 0; i < count; ++i) {
                        write_val(dst + i * w, (uint64_t)fv.val, w, a->opts.big_endian);
                    }
                }
                break;

            case ATOM_ALIGN:
                if (dst && at->size > 0 && at->u.align.fill != 0) {
                    if (at->u.align.fill <= 0xFF) {
                        memset(dst, (int)at->u.align.fill, at->size);
                    } else {
                        for (uint32_t i = 0; i + 1 < at->size; i += 2) {
                            write_val(dst + i, at->u.align.fill, 2, a->opts.big_endian);
                        }
                    }
                }
                break;

            case ATOM_INST:
                if (a->cpu && a->cpu->emit_inst) {
                    if (!a->cpu->emit_inst(a, sec, at, dst)) {
                        /* error already reported */
                    }
                }
                break;
            }
        }
    }

    return a->diag.error_count == 0;
}

bool asm_write_listing(const Assembly *a, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "chasm: error: cannot open listing file '%s'\n", path);
        return false;
    }

    fprintf(f, "CHasm Assembly Listing: %s\n", a->opts.input_file ? a->opts.input_file : "<input>");
    fprintf(f, "CPU: %s  Format: %s  Opt: %s\n\n",
            a->opts.cpu_model ? a->opts.cpu_model : "68000",
            a->opts.output_format ? a->opts.output_format : "bin",
            a->opts.no_opt ? "off" : "on");

    for (const Section *sec = a->sections_head; sec; sec = sec->next) {
        const char *st = (sec->type == SEC_CODE) ? "CODE" : (sec->type == SEC_DATA ? "DATA" : "BSS");
        const char *sm = (sec->mem == MEM_CHIP) ? "CHIP" : (sec->mem == MEM_FAST ? "FAST" : "ANY");
        fprintf(f, "=== SECTION %s (%s, %s) — %u bytes ===\n",
                sec->name ? sec->name : "CODE", st, sm, sec->size);

        for (const Atom *at = sec->head; at; at = at->next) {
            if (at->kind == ATOM_LINE) continue;
            if (at->kind == ATOM_LABEL) {
                fprintf(f, "%08X:                          %s:\n", at->pc, at->u.label.sym->name);
                continue;
            }
            if (at->size == 0) continue;

            fprintf(f, "%08X: ", at->pc);
            if (sec->type == SEC_BSS || !sec->bytes) {
                fprintf(f, "<bss %u bytes>", at->size);
            } else {
                uint32_t show = at->size > 8 ? 8 : at->size;
                for (uint32_t i = 0; i < show; ++i) {
                    fprintf(f, "%02X ", sec->bytes[at->pc + i]);
                }
                for (uint32_t i = show; i < 8; ++i) {
                    fprintf(f, "   ");
                }
                if (at->size > 8) fprintf(f, "... (%uB)", at->size);
            }
            if (at->loc.file && at->loc.line > 0) {
                fprintf(f, " ; %s:%u", at->loc.file, at->loc.line);
            }
            fprintf(f, "\n");
        }
        fprintf(f, "\n");
    }

    fprintf(f, "=== SYMBOLS ===\n");
    for (const Symbol *s = a->symtab.head; s; s = s->next_all) {
        if (s->flags & SYM_FLAG_LOCAL) continue;
        const char *k = (s->kind == SYM_LABEL) ? "LBL"
                      : (s->kind == SYM_EQU)   ? "EQU"
                      : (s->kind == SYM_SET)   ? "SET"
                      : (s->kind == SYM_EXTERN)? "EXT" : "UND";
        fprintf(f, "  %-3s %s%08llX  %s%s\n",
                k, (s->flags & SYM_FLAG_EXPORT) ? "*" : " ",
                (unsigned long long)s->value, s->name,
                (s->kind == SYM_LABEL && s->section) ? "" : "");
    }

    fclose(f);
    return true;
}
