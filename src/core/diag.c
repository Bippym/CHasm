#include "diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void diag_init(DiagCtx *d) {
    d->error_count = 0;
    d->warning_count = 0;
    d->max_errors = 50;
    d->quiet = false;
    d->warnings_as_errors = false;
    d->suppressed_count = 0;
}

void diag_suppress_warning(DiagCtx *d, int warn_id) {
    if (d->suppressed_count < DIAG_MAX_SUPPRESSED) {
        d->suppressed_warnings[d->suppressed_count++] = warn_id;
    }
}

bool diag_is_suppressed(const DiagCtx *d, int warn_id) {
    for (uint32_t i = 0; i < d->suppressed_count; ++i) {
        if (d->suppressed_warnings[i] == warn_id) {
            return true;
        }
    }
    return false;
}

static void print_loc(SourceLoc loc) {
    if (loc.file) {
        if (loc.col > 0) {
            fprintf(stderr, "%s:%u:%u: ", loc.file, loc.line, loc.col);
        } else if (loc.line > 0) {
            fprintf(stderr, "%s:%u: ", loc.file, loc.line);
        } else {
            fprintf(stderr, "%s: ", loc.file);
        }
    } else {
        fprintf(stderr, "chasm: ");
    }
}

void diag_error(DiagCtx *d, SourceLoc loc, const char *fmt, ...) {
    d->error_count++;
    if (d->error_count > d->max_errors) {
        return;
    }
    print_loc(loc);
    fprintf(stderr, "error: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

void diag_warn(DiagCtx *d, int warn_id, SourceLoc loc, const char *fmt, ...) {
    if (diag_is_suppressed(d, warn_id)) {
        return;
    }
    if (d->warnings_as_errors) {
        d->error_count++;
        print_loc(loc);
        fprintf(stderr, "error (W%d): ", warn_id);
    } else {
        d->warning_count++;
        if (d->quiet) return;
        print_loc(loc);
        fprintf(stderr, "warning %d: ", warn_id);
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

void diag_fatal(DiagCtx *d, SourceLoc loc, const char *fmt, ...) {
    d->error_count++;
    print_loc(loc);
    fprintf(stderr, "fatal error: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(1);
}
