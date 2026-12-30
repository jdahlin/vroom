# Exceptions in VIR and the back ends

Open steps with an issue: [#2106](https://github.com/jdahlin/vroom/issues/2106).

Itanium C++ ABI zero-cost exceptions (level I unwinding, level II `__cxa_*`, a
language-specific data area in GCC's format) for arm64 and x86-64, through VIR at
every level.  **Built**; SPEC-vir.md 8.8 specifies the constructs.  This file
keeps how the pieces fit and what is open.

| Step | What | Where |
|---|---|---|
| E1 | C's cleanup variables run on unwind with `-fexceptions` | `codegen/vir/exceptions.cpp` |
| E2 | arm64: call-site records, landing pads, `.gcc_except_table`, the personality | `arch/a64/codegen/eh.cpp`, `codegen/eh-table.cpp` |
| E3 | try and catch, the type table | `codegen/eh-table.cpp` |
| E4 | VIR's `invoke`, `landingpad`, `resume`, `ehtypeid`; verifier rules | `vir/` |
| E5, E6 | the builder and both lowerings | `codegen/vir/exceptions.cpp`, `arch/*/vir/` |
| E7 | inlining at an `invoke`: the copy's calls unwind to the caller's pad | `vir/inline.cpp` |
| E8 | C++: throw, handlers, function try blocks, destructors on unwind, exception specifications | `frontend/cplusplus/sema/`, its `lower/exceptions.cpp` |

Tests: `vtest eh` (43 cases, C and C++, `-O0` to `-O3`), and the C++ run tests
that throw.  Windows x64 has its own tables (`platform/win/unwind.cpp`,
PLAN-win64.md, PLAN-msvc-host.md).

How it works, in short: a call under a live cleanup or a try is an `invoke` that
ends its block, with an unwind edge to a landing pad.  No value may move on an
unwind edge, so a value read in a pad is in a callee-saved register or a slot.
Call-site ranges come from labels around each call, written after the record
clean-ups; a call outside every range would terminate, so calls without a pad
are listed too.

## Open

- A callee with landing pads of its own is not inlined at an `invoke`.
- A slot read in a block a landing pad reaches is not promoted, so locals of
  functions with a try stay in memory.
- `nounwind` is not inferred for calls clang proves cannot throw; their pads
  stay.
- `-fnon-call-exceptions`, `-fsjlj-exceptions` and Apple's compact unwind are
  not planned.
