# CHasm — Clean-Room M68k Assembler & Amiga Hunk Toolchain

**CHasm** is a fast, zero-dependency, clean-room **C11** retargetable assembler and AmigaDOS Hunk toolchain written from scratch from public Motorola M68000 Family and AmigaDOS specifications.

## Tools Included

| Tool | Purpose |
|---|---|
| **`chasm`** | Retargetable assembler (M68000–M68060, 68881/68882/040/060 FPU, 68851/030/040/060 MMU; Motorola / Devpac / ASM-One syntax; `-Fbin`, `-Fhunk`, `-Fhunkexe`) |
| **`chlink`** | AmigaDOS Hunk linker (`-bamigahunk`, `-M` link map, `-s` strip, `-gc-sections`, selective `.lib`/`.a` library linking) |
| **`chunk`** | Amiga Hunk object & executable inspector and M68k disassembler (`chunk [-d] <file>`) |
| **`chlib`** | Amiga static library archiver (`chlib c <out.lib> <objs...>`, `chlib t <in.lib>`) |

## Building

### Windows (MSVC Build Tools)
```powershell
.\build.ps1
```

### Linux / macOS / MinGW
```sh
make
```

## Quick Usage

```sh
# Assemble an Amiga Hunk object with 68020 + line debug + listing
chasm -Fhunk -m68020 -linedebug -L main.lst -o main.o main.s

# Create a static library
chlib c mylib.lib util.o math.o

# Link into an AmigaDOS Hunk executable with link map
chlink -bamigahunk -M -o mygame main.o mylib.lib

# Inspect & disassemble the linked executable
chunk -d mygame
```

## Architecture

- `src/core/` — Arena allocator, FNV-1a interned string pool, diagnostics, scoped symbol table, relocatable expression AST, Section/Atom IR, multi-pass relaxation engine, listing writer.
- `src/syntax/mot/` — Full Motorola / Devpac / ASM-One lexer, Pratt expression parser, preprocessor (`include`, `incbin`, `incdir`, macros, `rept`, conditionals, `equr`/`reg`, `rs`/`so`/`fo`).
- `src/cpu/m68k/` — M68000–M68060 + FPU + PMMU EA parser, encoder, relaxation & peephole optimizer (behind pluggable `CpuBackend` vtable).
- `src/output/` — Flat binary (`-Fbin`) and Amiga Hunk (`-Fhunk`, `-Fhunkexe`) emitters (behind pluggable `OutputBackend` vtable).
- `src/link/chlink.c` — Amiga Hunk linker.
- `src/tools/chunk.c`, `src/tools/chlib.c` — Hunk inspector/disassembler and static library archiver.

## Running Tests

```powershell
.\tests\run_all.ps1
```
