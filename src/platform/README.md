# platform: per target OS

Selected by the target, not the host (host code is in `../port/`).

| Path | What |
|---|---|
| [linux/](linux/) | ELF writer |
| [darwin/](darwin/) | Mach-O writer and linker |
| [win/](win/) | COFF writer and PE linker (Windows x64, [PLAN-win64](../../doc/PLAN-win64.md); arm64, [PLAN-win-arm64](../../doc/PLAN-win-arm64.md)) |
