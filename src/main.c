#include "core/ir.h"
#include "core/relax.h"
#include "cpu/cpu.h"
#include "syntax/syntax.h"
#include "output/output.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHASM_VERSION "0.1.0"

static void print_usage(void) {
    printf("CHasm %s — Clean-Room Retargetable Assembler (m68k / mot)\n", CHASM_VERSION);
    printf("Usage: chasm [options] <input.s>\n");
    printf("Options:\n");
    printf("  -o <file>         Output file (default: a.out)\n");
    printf("  -L <file>         Write assembly listing file\n");
    printf("  -F<format>        Output format: bin (default), hunk, hunkexe\n");
    printf("  -m<cpu>           Target CPU: 68000 (default), 68010, 68020, 68030, 68040, 68060\n");
    printf("  -I<dir>           Add include search directory\n");
    printf("  -D<sym>[=<val>]   Define symbol (default value 1)\n");
    printf("  -linedebug        Emit line debug information\n");
    printf("  -nowarn=<n>       Suppress warning number <n>\n");
    printf("  -no-opt           Disable branch/instruction optimizations\n");
    printf("  -quiet            Suppress informational output and warnings\n");
    printf("  -h, --help        Show this help\n");
}

static void add_cli_define(Assembly *a, const char *def) {
    const char *eq = strchr(def, '=');
    char name[256];
    int64_t val = 1;
    if (eq) {
        size_t nlen = (size_t)(eq - def);
        if (nlen >= sizeof(name)) nlen = sizeof(name) - 1;
        memcpy(name, def, nlen);
        name[nlen] = '\0';
        val = strtoll(eq + 1, NULL, 0);
    } else {
        strncpy(name, def, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
    }
    Symbol *sym = symtab_get_or_create(&a->symtab, name);
    sym->kind = SYM_EQU;
    sym->flags |= SYM_FLAG_DEFINED;
    sym->value = val;
}

int main(int argc, char **argv) {
    Assembly a;
    asm_init(&a);

    a.opts.output_file = "a.out";
    a.opts.output_format = "bin";
    a.opts.cpu_model = "68000";

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage();
            asm_free(&a);
            return 0;
        } else if (strcmp(arg, "--version") == 0) {
            printf("chasm %s\n", CHASM_VERSION);
            asm_free(&a);
            return 0;
        } else if (strcmp(arg, "-o") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "chasm: error: -o requires an argument\n");
                asm_free(&a);
                return 1;
            }
            a.opts.output_file = argv[++i];
        } else if (strncmp(arg, "-L", 2) == 0) {
            a.opts.listing_file = arg[2] ? (arg + 2) : (i + 1 < argc ? argv[++i] : NULL);
        } else if (strncmp(arg, "-F", 2) == 0) {
            a.opts.output_format = arg + 2;
        } else if (strncmp(arg, "-m", 2) == 0) {
            if (strcmp(arg + 2, "68881") != 0 && strcmp(arg + 2, "68882") != 0 &&
                strcmp(arg + 2, "68851") != 0) {
                a.opts.cpu_model = arg + 2;
            }
        } else if (strncmp(arg, "-I", 2) == 0) {
            const char *dir = arg[2] ? (arg + 2) : (i + 1 < argc ? argv[++i] : NULL);
            if (dir && a.opts.include_dir_count < CHASM_MAX_INCLUDES) {
                a.opts.include_dirs[a.opts.include_dir_count++] = dir;
            }
        } else if (strncmp(arg, "-D", 2) == 0) {
            const char *def = arg[2] ? (arg + 2) : (i + 1 < argc ? argv[++i] : NULL);
            if (def) add_cli_define(&a, def);
        } else if (strcmp(arg, "-linedebug") == 0) {
            a.opts.line_debug = true;
        } else if (strncmp(arg, "-nowarn=", 8) == 0) {
            diag_suppress_warning(&a.diag, atoi(arg + 8));
        } else if (strcmp(arg, "-no-opt") == 0) {
            a.opts.no_opt = true;
        } else if (strcmp(arg, "-quiet") == 0) {
            a.diag.quiet = true;
        } else if (arg[0] == '-') {
            fprintf(stderr, "chasm: warning: ignoring unknown option '%s'\n", arg);
        } else {
            a.opts.input_file = arg;
        }
    }

    if (!a.opts.input_file) {
        fprintf(stderr, "chasm: error: no input file specified\n");
        asm_free(&a);
        return 1;
    }

    a.cpu = &cpu_m68k_backend;
    a.syntax = &syntax_mot_backend;

    if (strcmp(a.opts.output_format, "bin") == 0) {
        a.output = &output_bin_backend;
    } else if (strcmp(a.opts.output_format, "hunk") == 0) {
        a.output = &output_hunk_backend;
    } else if (strcmp(a.opts.output_format, "hunkexe") == 0) {
        a.output = &output_hunkexe_backend;
    } else {
        fprintf(stderr, "chasm: error: unknown output format '%s'\n", a.opts.output_format);
        asm_free(&a);
        return 1;
    }

    if (a.cpu->init && !a.cpu->init(&a)) {
        asm_free(&a);
        return 1;
    }

    if (!a.syntax->parse_file(&a, a.opts.input_file)) {
        asm_free(&a);
        return 1;
    }

    if (!asm_layout_and_emit(&a)) {
        asm_free(&a);
        return 1;
    }

    if (!a.output->write_file(&a, a.opts.output_file)) {
        asm_free(&a);
        return 1;
    }

    if (a.opts.listing_file) {
        asm_write_listing(&a, a.opts.listing_file);
    }

    if (!a.diag.quiet) {
        uint32_t total_bytes = 0;
        for (Section *s = a.sections_head; s; s = s->next) {
            total_bytes += s->size;
        }
        printf("chasm %s: assembled %s -> %s (%u bytes)\n",
               CHASM_VERSION, a.opts.input_file, a.opts.output_file, total_bytes);
    }

    asm_free(&a);
    return 0;
}
