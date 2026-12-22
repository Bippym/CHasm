#include "../output.h"

#include <stdio.h>

static bool out_bin_write(Assembly *a, const char *output_path) {
    FILE *f = fopen(output_path, "wb");
    if (!f) {
        SourceLoc loc = { output_path, 0, 0 };
        diag_error(&a->diag, loc, "cannot open output file '%s'", output_path);
        return false;
    }

    for (Section *sec = a->sections_head; sec; sec = sec->next) {
        if (sec->type == SEC_BSS || sec->size == 0) continue;
        if (sec->bytes) {
            if (fwrite(sec->bytes, 1, sec->size, f) != sec->size) {
                SourceLoc loc = { output_path, 0, 0 };
                diag_error(&a->diag, loc, "failed writing to '%s'", output_path);
                fclose(f);
                return false;
            }
        }
    }

    fclose(f);
    return true;
}

const OutputBackend output_bin_backend = {
    .name = "bin",
    .write_file = out_bin_write
};
