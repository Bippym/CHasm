#ifndef CHASM_SYNTAX_H
#define CHASM_SYNTAX_H

#include "../core/ir.h"
#include <stdbool.h>
#include <stddef.h>

struct SyntaxBackend {
    const char *name;
    bool (*parse_file)(Assembly *a, const char *filename);
    bool (*parse_buffer)(Assembly *a, const char *filename, const char *src, size_t len);
};

extern const SyntaxBackend syntax_mot_backend;

#endif /* CHASM_SYNTAX_H */
