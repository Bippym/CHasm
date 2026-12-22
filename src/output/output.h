#ifndef CHASM_OUTPUT_H
#define CHASM_OUTPUT_H

#include "../core/ir.h"
#include <stdbool.h>

struct OutputBackend {
    const char *name;
    bool (*write_file)(Assembly *a, const char *output_path);
};

extern const OutputBackend output_bin_backend;
extern const OutputBackend output_hunk_backend;
extern const OutputBackend output_hunkexe_backend;

#endif /* CHASM_OUTPUT_H */
