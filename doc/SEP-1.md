# SEP-1 — Read-only semantic queries without an analysis argument

Proposed, 2026-12-18. Based on main at 946a93b02.
Companion to `PLAN-sema-handles.md`.

## Status

| Stage | Description | State |
|---|---|---|
| S0 | Inventory and baseline | done |
| S1 | Bind the analysis before changing any calls | done |
| S2 | Prove isolation and measure a pilot | done |
| S3 | Migrate entity queries | done |
| S4 | Remove read-only parameters across modules | done |
| S5 | Acceptance and cleanup | done |

---

## Specification

Remove the analysis argument from entity queries and from most read-only
helpers across the C++ front end. Keep typed, four-byte entity handles in
locals, parameters and persistent records. Keep `EntityIndex` inside the same
constrained APIs as before. No second family of handle types.

```cpp
// Before
base.cls(analysis).polymorphic(analysis)
// After
base.cls().polymorphic()
```

A handle identifies an entity relative to the analysis active on this
thread. One thread can have several live analyses. Only the innermost
binding supplies implicit reads. A handle copied from a frozen prefix into
a child resolves in the child. An unrelated unit can have the same index
and a completely different entity. No check on four bytes can distinguish
them. Enforce the choice of unit at entry points.

---

## S0 — Inventory and baseline

### Handle and record sizes

Measured on x86-64 Linux (Clang 23.1.6, `-std=gnu++23`, `946a93b02`), with
`static_assert`s added in `src/frontend/cplusplus/sema/entities.cpp`:

| Type | Size (bytes) |
|---|---|
| `sema::Class` | 4 |
| `sema::Declared` | 4 |
| `Optional<sema::Class>` | 4 |
| `Optional<sema::Declared>` | 4 |
| `sema::Base` | 4 |
| `sema::Scope` | 4 |
| `ExpressionMeaning` | 64 |
| `AnalysedExpression` | 88 |
| `DeclaredName` | 28 |
| `SemanticAnalysis::LookupResult` | 32 |

### Before counts (`const SemanticAnalysis &`)

Initial `git grep` line count on `main` (`946a93b02`): **347** matching lines
across `src/frontend/cplusplus` and `src/include/frontend/cplusplus`:
- `sema/`: 194
- `abi/`: 49
- `emit/`: 35
- `dump/`: 15
- `sema.h`: 20
- elsewhere: 34

### Baseline test results

From `src/` (`vcc` preset, `-j 6`):
- `cxx-run -O 0`: 3069 passed, 0 failed, 12 xfail, 0 xpass, 4 dropped (3.0 s)
- `cxx-run -O 2`: 3081 passed, 0 failed, 0 xfail, 0 xpass, 4 dropped (3.4 s)
- `cxx-sema`: 4954 passed, 0 failed, 0 dropped (5.98 s)
- `diag`: 406 passed, 0 failed (0.03 s)
- `cxx-prefix`: 3085 passed, 0 failed (1.82 s)
- `cxx-mangle`: 15 passed, 0 failed (0.01 s)
### S5 Final Results

#### Before/after counts (non-local `const SemanticAnalysis &`)

| Module | S0 Before | S5 After | Delta |
|---|---:|---:|---:|
| `sema/` | 194 | 12 | -94% |
| `abi/` | 49 | 16 | -67% |
| `emit/` | 35 | 11 | -69% |
| `dump/` | 15 | 7 | -53% |
| **Total (all C++ front end)** | **347** | **76** | **-78%** |

Remaining 76 occurrences are reviewed exceptions under S4 rules 3–4:
- Owning operation structs holding a reference (`ItaniumMangler`, `VisibilityRules`, `VtableLayout`, `TreeChecker`, `CEmitter`, `Template`, `Specialization`, `Compound`).
- Public entry points forwarding into owning structs (`itanium_*_name`, `microsoft_class_layout`, `microsoft_member_pointer_layout`, `microsoft_type_encoding`, `microsoft_symbol_name`, `dump_analysis`, `check_tree`, `dump_tree`).
- Explicit different-analysis / binding / lifetime interfaces (`share_from(const SemanticAnalysis &)`, `AnalysisBoundary::with`, `AmbientAnalysis`, deleted copy operations).

#### S5 Verification (`vcc` preset, `-j 6`, `-Werror`)

- `ambient-analysis-test`: ok (nested binding, synchronized threads, unbound negative test exit 70, `longjmp` recovery + subsequent job, prefix copy-on-write)
- `cxx-run -O 0`: 3069 passed, 0 failed (2.6 s vs 3.0 s S0)
- `cxx-run -O 1`: 3081 passed, 0 failed (2.6 s)
- `cxx-run -O 2`: 3081 passed, 0 failed (2.6 s vs 3.4 s S0)
- `cxx-run -O 3`: 3081 passed, 0 failed (2.7 s)
- `cxx-sema`: 4954 passed, 0 failed (5.26 s vs 5.98 s S0)
- `cxx-prefix`: 3085 passed, 0 failed (1.77 s vs 1.82 s S0)
- `cxx-mangle`: 15 passed, 0 failed (0.00 s)
- `cxx-mangle-unit`: 45 passed, 0 failed (0.01 s)
