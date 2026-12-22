#ifndef CHASM_CPU_H
#define CHASM_CPU_H

#include "../core/ir.h"
#include <stdbool.h>
#include <stdint.h>

struct CpuBackend {
    const char *name;
    bool big_endian;
    bool (*init)(Assembly *a);
    bool (*parse_inst)(Assembly *a, SourceLoc loc, const char *mnemonic, const char *operands);
    uint32_t (*relax_inst)(Assembly *a, Section *sec, Atom *at, bool locked);
    bool (*emit_inst)(Assembly *a, Section *sec, Atom *at, uint8_t *dst);
};

extern const CpuBackend cpu_m68k_backend;

#endif /* CHASM_CPU_H */
