#ifndef CHASM_DIAG_H
#define CHASM_DIAG_H

#include <stdbool.h>
#include <stdint.h>

typedef struct SourceLoc {
    const char *file;
    uint32_t line;
    uint32_t col;
} SourceLoc;

#define DIAG_MAX_SUPPRESSED 64

typedef struct DiagCtx {
    uint32_t error_count;
    uint32_t warning_count;
    uint32_t max_errors;
    bool quiet;
    bool warnings_as_errors;
    int suppressed_warnings[DIAG_MAX_SUPPRESSED];
    uint32_t suppressed_count;
} DiagCtx;

void diag_init(DiagCtx *d);
void diag_suppress_warning(DiagCtx *d, int warn_id);
bool diag_is_suppressed(const DiagCtx *d, int warn_id);

void diag_error(DiagCtx *d, SourceLoc loc, const char *fmt, ...);
void diag_warn(DiagCtx *d, int warn_id, SourceLoc loc, const char *fmt, ...);
void diag_fatal(DiagCtx *d, SourceLoc loc, const char *fmt, ...);

#endif /* CHASM_DIAG_H */
