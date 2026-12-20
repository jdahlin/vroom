# PLAN-sema2: the C++ semantic rules rewritten, behind -fsema2

Status: S2-1 done: `int main() { return 0; }` analysed by sema2 alone
(`-fsyntax-only`); S2-2 (code generation) next.

## Why

`SemanticAnalysis` owns practically everything: 145k lines of analysis,
13.5k in `sema.h`, 31 files outside sema that name it.  We know what we
want instead; this plan writes it from nothing, one rule at a time.

## The rule: zero code from the old analysis

sema2 (`src/frontend/cplusplus/sema2/`) includes nothing of `sema/` or
`sema.h` and calls none of it: not its storage, its tables, its result
codes or its helpers.  What it shares with the rest of the front end is
what comes before analysis: the parser's syntax tree read through the
grammar views (`syntax.h`, `syntax-views.inc`) and the token stream.  The
hazards of the old code (output parameters, `VTRY`, sentinel indexes,
positional child access, manual state restoration, raw table indexing) do
not come across, because nothing comes across.

With `-fsema2` the driver (`driver/compile.cpp`) runs sema2 in place of the
old analysis, right after the parse.  There is no fallback: what sema2 has
no rule for yet is an error naming its subclause ("-fsema2 does not analyse
X yet [label]").  Without the flag nothing changes.

## Scope: C++20, measured on clang's tests

sema2 follows C++20 (n4861) alone: `-fsema2` with another `-std=` is an
error.  Its measure is `vtest sema2`: the 978 C++20 runs (last `-std=` is
c++20, gnu++20 or c++2a, as `cxx-sema --by-std` counts them) of cxx-sema's
tests (clang/test/CXX, SemaCXX, SemaTemplate, src/test/cxx/sema), judged
against clang's recorded error lines (`src/test/cxx/sema/clang-oracle.tsv`,
no clang runs): agree, not yet (a refusal), not parsed (the parser's or
preprocessor's errors stop sema2), wrong and crash (always failures).
`src/test/cxx/sema2/clang-cxx20.tsv` is the ratchet: an agreeing run must go
on agreeing, a new one is blessed in the commit that made it.  The summary
tallies refusals by subclause in the tests' own files: what to write next.

Baseline (S2-1): 3 agree, 877 not yet, 98 not parsed, 0 wrong; 12035
refusals: [dcl.pre] 5766 (simple-declarations), [namespace.def] 2026,
[temp.pre] 1301, [basic.fundamental] 1125, [dcl.fct] 681, ...

## Layers

| Layer | Responsibility | Where |
|---|---|---|
| Syntax | typed grammar productions | `syntax-views.inc` (exists) |
| Rules | the standard as executable pseudocode | `sema2/rules/CLAUSE/` |
| Model | types, declarations, scopes, expressions, statements | `sema2/model/` |
| Context | what a rule may ask: diagnostics, scopes, instantiation, evaluation | `sema2/context/` |
| Storage | tables, indexes, interning | `sema2/storage/` |

A rule knows nothing of storage: someone reading the standard can review it
without knowing the representation.  Rules cite `[label]/paragraph` of
n4861 (`work/spec/cxx-spec/`) and follow its words; an extension is
`[ext:NAME]`, never mixed into a standard rule.

## How it grows (very slowly)

- One piece at a time: the smallest program that needs one more rule.  The
  piece adds exactly the model, context and storage that rule needs, named
  as the standard names it, and nothing ahead of its consumer.
- Each piece comes with tests: inputs sema2 accepts, and the refusal of
  what it does not take yet.
- Error handling (`Result<T>`: diagnostics, substitution failure,
  speculation, recovery) is designed by the first rule that can find a
  program ill-formed, not before.
- Code generation: sema2 has none yet (`-fsyntax-only` only).  It gets its
  own path to VIR (the `vir-build/` library, not the old lowering's input)
  when a whole program can be analysed.

## Names and locations

The model never holds a token.  An entity's name is a `Name`
(`model/name.h`, [basic.pre]/4: so far the identifier's number); where it
was written is a `Location` (`model/location.h`), opaque: only the context
makes one, from syntax, and reads it, to report a diagnostic.  Rules hand
the context syntax elements; tokens are read in `syntax/` and in the
context alone.

## Open questions

- The grammar views lack a few alternatives' parts (`return`'s operand,
  `noptr-declarator parameters-and-qualifiers`' noptr-declarator); sema2
  reads them in `syntax/syntax.h`, one named reader per production, until
  the views have them.
- `Analysed<T>` (an Optional: none after a diagnostic) stands in for the
  error design.

## Steps

- **S2-0** (done): `-fsema2`, the driver entry, `Diagnostics` (refusals),
  `[basic.link]/1` the translation unit, `[dcl.pre]/7` the
  empty-declaration.
- **S2-1** (done): `int main() { return 0; }`, every alternative of each
  production it passes through a named stub.  Model (`model/`, one class a
  header, handles on `storage/`): `Handle`, `Type` (fundamental types),
  `Expression`, `Statement`, `Declaration` and `Function : Declaration`
  (a `Method : Function` later).  Context: `Context` (diagnostics, the
  lexer's answers, the model's constructors, `Analysed<T>`), the RAII
  `FunctionScope`.  Rules, a class per clause: `DeclarationRules`
  ([dcl.pre], [dcl.fct.def.general], [dcl.spec], [dcl.type.simple],
  [dcl.decl], [dcl.fct]), `MainFunction` ([basic.start.main]),
  `StatementRules` ([stmt.pre], [stmt.block], [stmt.jump], [stmt.return]),
  `ExpressionRules` ([expr.pre], [expr.prim.literal], [lex.icon]),
  `InitializationRules` ([dcl.init]/17 copy-initialization).  Tests:
  `src/test/diag/sema2-*.cpp`; `vtest --check cxx-layering` fails a sema2
  file that includes the old analysis.
- **S2-1b** (done): `[dcl.pre]` simple-declarations at namespace scope:
  `int` variables with no initializer or `= expression`
  ([dcl.init]/15-17), several init-declarators ([dcl.decl]/3), function
  declarations before a definition; the global namespace as a `Scope`
  with redeclaration rules ([basic.scope.declarative]/4, [basic.def.odr]/1,
  [over.load]/2 on the return type, [basic.start.main]/3 a variable
  `main`).  `vtest sema2`: 4 agree, [dcl.pre] refusals 5766 -> 2607
  (what is left is static_assert-declarations); runs first refused at
  [class.pre] now that a class declaration is refused as such.
- **S2-2**: that program compiled and run: sema2's model to VIR, with
  [basic.start.main]/5 (flowing off main's end returns 0).
- then the rest of `[stmt]`, the architectural prototype, then types;
  variables, aliases, enumerations; lookup and namespaces; expressions and
  conversions; initialization; functions and calls; overload resolution;
  classes; special members; constant evaluation; templates; constraints;
  the rest; the old analysis deleted.
