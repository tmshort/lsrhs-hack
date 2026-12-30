# First-pass generator: do not run

`gen_foundation.py` (with `funcmap.py` and `ctx.py`) produced the first version of `src/hack.h`, `src/proto_m*.h`,
`src/globals.c`, `src/stubs.c` and the name tables in `analysis/` from the decompilation.  That output was then edited
by hand for a long time, so **running this script now would overwrite the real source with the first-pass versions**
(placeholder names, wrong types, no later fixes).  It is kept only as a record of how the analysis tables were made.
The paths it writes to are the live source files; treat the generated files in `analysis/` (`names.tsv`, `funcs.tsv`) as
historical.
