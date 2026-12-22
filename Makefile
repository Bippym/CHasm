CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -O2

CHASM_SRCS = \
	src/main.c \
	src/core/arena.c \
	src/core/strpool.c \
	src/core/diag.c \
	src/core/symtab.c \
	src/core/expr.c \
	src/core/ir.c \
	src/core/relax.c \
	src/syntax/mot/mot_expr.c \
	src/syntax/mot/mot_parse.c \
	src/cpu/m68k/m68k_ea.c \
	src/cpu/m68k/m68k_enc.c \
	src/output/bin/out_bin.c \
	src/output/hunk/out_hunk.c

all: build/chasm build/chlink build/chunk build/chlib

build/chasm: $(CHASM_SRCS)
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(CHASM_SRCS)

build/chlink: src/link/chlink.c
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

build/chunk: src/tools/chunk.c
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

build/chlib: src/tools/chlib.c
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf build
