# arch: per-CPU code

`a64/` (arm64) and `x64/` (x86-64), each cut the same way: `as/` (assembler syntax and encoder), `codegen/` (calling conventions, machine records, their clean-ups, printer and encoder), `vir/` (from allocated VIR to records, and the passes about this CPU's own opcodes), `obj/` (fixups), `ld/` (relocations).
The shared counterparts are `../codegen/`, `../vir/`, `../obj/` and `../ld/`.
