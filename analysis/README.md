# analysis/

What is kept here, and what is not.

**In the repository** (the notes and tables written for this work):
- [`NOTES.md`](NOTES.md), [`NOTES_m1.md`](NOTES_m1.md) .. [`NOTES_m9.md`](NOTES_m9.md): facts and open questions from reconstructing each part of the program;
  [`NOTES_integration.md`](NOTES_integration.md): the deliberate differences from `HACK.EXE`, the defects found, how it was verified.
- `names.tsv`, `funcs.tsv`, `globals.tsv`: name tables from the first analysis pass.  They still use the placeholder names
  (`fn_XXXX`, `gv_XXXX`) and the EXE's addresses; the current names are in `src/`, where each function carries an
  `EXE fXXXX` comment.
- `functions2.txt`: per function of the EXE, its size, callees and the strings it uses (names as `fXXXX` = code offset).

**Not in the repository** (extracted from `HACK.EXE`, regenerated on demand and git-ignored):

| file | contents |
|---|---|
| `code.bin`, `ds.bin` | the code segment and the data segment of the EXE |
| `ds_image.c` | `ds.bin` as a C array (reference only, not compiled) |
| `ds_strings.txt` | the NUL-terminated strings of the data segment, as `offset text` |
| `decomp.c` | the Ghidra decompilation of all 291 functions (`FUN_1000_xxxx`, xxxx = code offset) |

To recreate them from your own copy of the EXE (default `../HACK.EXE`):

    tools/regen_analysis.sh                 # everything; needs python3 and Ghidra (analyzeHeadless) with a JDK
    tools/regen_analysis.sh --no-ghidra     # only code.bin, ds.bin, ds_image.c and ds_strings.txt
    tools/regen_analysis.sh path/to/HACK.EXE

`code.bin`, `ds.bin`, `ds_image.c`, `decomp.c` and `functions2.txt` come out byte for byte identical to the ones this work
was done with (checked with Ghidra 12.2 on OpenJDK 25; other Ghidra versions may decompile some functions differently).
`ds_strings.txt` is a new listing of the same strings: the script that wrote the original listing was not kept, so it
differs in how it splits some strings.
