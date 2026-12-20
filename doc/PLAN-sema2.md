# PLAN-sema2: the C++ semantic rules rewritten, behind -fsema2

Status: S2-0 done (the flag, the entry, the empty translation unit).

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

## Steps

- **S2-0** (done): `-fsema2`, the driver entry, `Diagnostics` (refusals),
  `[basic.link]/1` the translation unit, `[dcl.pre]/7` the
  empty-declaration.
- **S2-1**: `int main() { return 0; }`: `[dcl.spec]` the `int`
  type-specifier and the first type model ([basic.fundamental]),
  `[dcl.fct]` the declarator, `[dcl.fct.def.general]` the definition,
  `[basic.start.main]`, `[stmt.block]`, `[stmt.return]`, `[lex.icon]` the
  literal and the first expression and statement models.
- **S2-2**: that program compiled and run: sema2's model to VIR.
- then the rest of `[stmt]`, the architectural prototype, then types;
  variables, aliases, enumerations; lookup and namespaces; expressions and
  conversions; initialization; functions and calls; overload resolution;
  classes; special members; constant evaluation; templates; constraints;
  the rest; the old analysis deleted.
