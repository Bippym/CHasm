/*
 * CHlib — Clean-Room Amiga Hunk Static Library Archiver (C11)
 * Commands:
 *   chlib c <out.lib> <a.o> [b.o ...]   Create static library from HUNK_UNIT objects
 *   chlib t <in.lib>                    List units and exported symbols
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHLIB_VERSION "0.1.0"

#define HUNK_UNIT      0x03E7u
#define HUNK_NAME      0x03E8u
#define HUNK_CODE      0x03E9u
#define HUNK_DATA      0x03EAu
#define HUNK_BSS       0x03EBu
#define HUNK_RELOC32   0x03ECu
#define HUNK_EXT       0x03EFu
#define HUNK_SYMBOL    0x03F0u
#define HUNK_DEBUG     0x03F1u
#define HUNK_END       0x03F2u

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static int cmd_create(const char *out_path, int count, char **files) {
    FILE *out = fopen(out_path, "wb");
    if (!out) {
        fprintf(stderr, "chlib: error: cannot create '%s'\n", out_path);
        return 1;
    }

    size_t total_bytes = 0;
    for (int i = 0; i < count; ++i) {
        FILE *in = fopen(files[i], "rb");
        if (!in) {
            fprintf(stderr, "chlib: error: cannot open '%s'\n", files[i]);
            fclose(out);
            return 1;
        }
        fseek(in, 0, SEEK_END);
        long sz = ftell(in);
        fseek(in, 0, SEEK_SET);
        if (sz < 8) {
            fprintf(stderr, "chlib: error: '%s' is not a valid Amiga Hunk object\n", files[i]);
            fclose(in);
            fclose(out);
            return 1;
        }
        uint8_t *buf = (uint8_t *)malloc((size_t)sz);
        size_t nr = fread(buf, 1, (size_t)sz, in);
        fclose(in);

        if (read_be32(buf) != HUNK_UNIT) {
            fprintf(stderr, "chlib: error: '%s' does not start with HUNK_UNIT\n", files[i]);
            free(buf);
            fclose(out);
            return 1;
        }
        fwrite(buf, 1, nr, out);
        total_bytes += nr;
        free(buf);
    }

    fclose(out);
    printf("chlib %s: created %s (%d object(s), %zu bytes)\n", CHLIB_VERSION, out_path, count, total_bytes);
    return 0;
}

static int cmd_list(const char *lib_path) {
    FILE *f = fopen(lib_path, "rb");
    if (!f) {
        fprintf(stderr, "chlib: error: cannot open '%s'\n", lib_path);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = (uint8_t *)malloc((size_t)sz);
    size_t len = fread(b, 1, (size_t)sz, f);
    fclose(f);

    size_t pos = 0;
    while (pos + 4 <= len) {
        uint32_t id = read_be32(b + pos) & 0x3FFFFFFFu;
        pos += 4;
        if (id == HUNK_UNIT) {
            uint32_t nl = read_be32(b + pos); pos += 4;
            size_t n = (size_t)nl * 4;
            while (n > 0 && b[pos + n - 1] == '\0') n--;
            printf("UNIT: %.*s\n", (int)n, (const char *)(b + pos));
            pos += (size_t)nl * 4;
        } else if (id == HUNK_NAME || id == HUNK_CODE || id == HUNK_DATA || id == HUNK_DEBUG) {
            uint32_t nl = read_be32(b + pos); pos += 4 + (size_t)nl * 4;
        } else if (id == HUNK_BSS) {
            pos += 4;
        } else if (id == HUNK_RELOC32) {
            while (pos + 4 <= len) {
                uint32_t cnt = read_be32(b + pos); pos += 4;
                if (cnt == 0) break;
                pos += 4 + (size_t)cnt * 4;
            }
        } else if (id == HUNK_EXT) {
            while (pos + 4 <= len) {
                uint32_t hdr = read_be32(b + pos); pos += 4;
                if (hdr == 0) break;
                uint8_t t = (uint8_t)((hdr >> 24) & 0xFF);
                uint32_t nl = hdr & 0x00FFFFFFu;
                if (t == 1 || t == 2) {
                    size_t n = (size_t)nl * 4;
                    while (n > 0 && b[pos + n - 1] == '\0') n--;
                    printf("  export %.*s\n", (int)n, (const char *)(b + pos));
                }
                pos += (size_t)nl * 4;
                if (t < 128) pos += 4;
                else { uint32_t cnt = read_be32(b + pos); pos += 4 + (size_t)cnt * 4; }
            }
        } else if (id == HUNK_SYMBOL) {
            while (pos + 4 <= len) {
                uint32_t nl = read_be32(b + pos); pos += 4;
                if (nl == 0) break;
                pos += (size_t)(nl + 1) * 4;
            }
        } else if (id == HUNK_END) {
            /* ok */
        } else {
            break;
        }
    }

    free(b);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("CHlib %s — Clean-Room Amiga Hunk Static Library Archiver\n", CHLIB_VERSION);
        printf("Usage:\n");
        printf("  chlib c <out.lib> <obj1.o> [obj2.o ...]\n");
        printf("  chlib t <in.lib>\n");
        return 1;
    }
    if (strcmp(argv[1], "c") == 0) {
        if (argc < 4) { fprintf(stderr, "chlib: error: 'c' requires output and at least one .o\n"); return 1; }
        return cmd_create(argv[2], argc - 3, argv + 3);
    }
    if (strcmp(argv[1], "t") == 0) {
        return cmd_list(argv[2]);
    }
    fprintf(stderr, "chlib: error: unknown command '%s'\n", argv[1]);
    return 1;
}
