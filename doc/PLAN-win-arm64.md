# Windows on arm64

Open steps with an issue: [#2114](https://github.com/jdahlin/vroom/issues/2114).

`aarch64-pc-windows-msvc` (also spelled `arm64-pc-windows-msvc`) as a target of `v++`, `vasm` and `vlink`, for C and C++,
from any host.  It shares what [PLAN-msvc.md](PLAN-msvc.md) describes for x64: Microsoft's names, class layout, virtual
tables, RTTI and exceptions.  This document has what differs, and what is left.

## References

Microsoft's documents decide; clang is the reference where they are silent.  Code cites them by title.

- [Overview of ARM64 ABI conventions](https://learn.microsoft.com/en-us/cpp/build/arm64-windows-abi-conventions):
  registers, arguments, returned values, the stack
- [Arm64 exception handling](https://learn.microsoft.com/en-us/cpp/build/arm64-exception-handling): `.pdata`, `.xdata`,
  the unwind codes, epilogue scopes
- [PE Format](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format): the machine type, relocations, directories

Arguments follow AAPCS64 but for the rules below (`arch/a64/vir/calling-convention.cpp`,
`frontend/cplusplus/sema/lower/objects.cpp`).

| | Windows on arm64 |
|---|---|
| Variadic function | every argument, the named ones too, as words of an imaginary stack whose first 64 bytes are x0-x7; floating-point values in general registers; a structure may be in both x7 and memory. clang's callers do not split it: [UPSTREAM-BUGS.md](UPSTREAM-BUGS.md) |
| `va_list` | a pointer; the callee stores x0-x7 right below its stack arguments |
| x18 | the thread environment block's address, never allocated |
| Class returned | an aggregate (C++14) copied and destroyed by its bytes: as C; any other class, and every class a member function returns: its address in x0 (x1 after `this`), and returned in x0 |
| Pointer to member function | a composite of 8 or 16 bytes, by its class's inheritance |
| Frame | each instruction of the prologue has its unwind code; a page or more is touched a page at a time (`arch/a64/codegen/frame-windows.cpp`) |
| Thread storage | `_tls_index`, the array at `[x18, #88]`, `:secrel_hi12:` and `:secrel_lo12:` |
| `_setjmp` | calls `_setjmpex` with the stack pointer at the function's entry, the frame the unwinder knows it by |

## Exceptions

As on x64: landing pads and a call-site table, read by `runtime/seh-handler.c`; the entry of a pad is
`seh-pad-arm64.S`.  The registers of the frame are `DISPATCHER_CONTEXT`'s `NonVolatileRegisters`.  A function with landing
pads addresses its frame from x29, and each pad makes room for its calls' stack arguments, since it runs below what threw.
`vccrt-arm64.lib` has both, and the build puts it beside `vlink`.

## Linking and running

`v++` does not link for MSVC targets; `vlink` does, as `lld-link` or `link.exe` would:

```
v++ --target=aarch64-pc-windows-msvc -O2 -c hello.c -o hello.obj
vlink /nologo /machine:arm64 /subsystem:console hello.obj msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib /out:hello.exe
wine hello.exe        # a Wine built for arm64
```

## Checked

- In the tree: `vas-obj` (`winarm64-*`: objects identical to clang's), `asm-shape/arm64-windows-*`,
  `driver-windows-arm64-image` (an image that vlink makes).
- In CI (`windows-arm64.yml`): programs of `cxx/run`, compiled on Linux by `msvc.yml`'s `cross` job, linked by link.exe, run and
  judged on an arm64 Windows by `vtest --msvc-run run`, with the x64 `vtest.exe` of `windows.yml` (Windows emulates it).  A vtest
  built for arm64 Windows would run the suites there: the host build (`src/msvc-environment.cmake`, `port/`) knows x64 alone.
- By hand under an arm64 Wine 12.0-rc3, at `-O0` to `-O3` (2026-12-29): functions of both compilers calling each other,
  in C and C++, linked by vlink and by lld-link; GCC's torture programs; the programs of `cxx/run` that include no header.

## Left to do

- **Functions over 1 MB** need several `.pdata` rows; `vasm` refuses them.
- **Branches over 128 MB**: vlink makes no range thunks and refuses the image (#2146).
- **Size**: packed `.pdata` rows and the single-epilogue form of `.xdata` are not used; clang uses both.
- **Refused**: what is refused for x64 (#2082, #2083), a pointer to a data member of a class with virtual bases among it.
- **Not tried**: Microsoft's own headers on arm64 (`<intrin.h>`, `<arm64_neon.h>`), arm64EC, exceptions between DLLs.
