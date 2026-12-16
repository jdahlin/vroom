# arch: per-CPU code

`a64/` (arm64) and `x64/` (x86-64), each cut the same way: `as/` (assembler syntax and encoder), `codegen/` (lowering from the AST walker), `vir/` (VIR's lowering), `obj/` (fixups), `ld/` (relocations).
The shared counterparts are `../codegen/`, `../vir/`, `../obj/` and `../ld/`.
