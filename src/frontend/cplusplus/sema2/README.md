# sema2: the C++ semantic rules, rewritten

The C++ semantic analysis and its lowering to VIR; the design is
`doc/PLAN-sema2.md`.  `vtest --check layering` keeps the layers apart, and
`--check cxx-record-writers` keeps `DeclarationRules` without state of its own.

See the [sema style guide](../../../../doc/STYLE-sema.md) for writing and
reviewing rules, model changes and measurements.

- `sema2.h`: the hand-off from the parser, the only header the driver
  includes: `Analysis` of a `Parser`, whose `translation_unit` runs the
  rules and whose `lower` makes the code.
- `syntax/`: the parse as the rules read it (`syntax::` names the grammar views).
- `rules/CLAUSE/`: the rules, a class per clause, a file per subclause; each
  follows the standard's words and cites `[label]/paragraph` (n4861).
  What has no rule yet is a stub that refuses, naming its subclause.
  clang's warnings about a whole body are files of their own:
  `rules/statement/unused-variable.cpp`, `unused-result.cpp` and
  `thread-safety.cpp` (`-Wthread-safety`: the locks held at each point of a
  function; its attributes are only kept when the option is given).
- `model/`: what the program means: `Type`, `Expression`, `Statement`,
  `Declaration`, `Function`, ...: one class a header, handles on storage.
- `context/`: what a rule may ask: diagnostics, the lexer's answers, the
  model's constructors, where analysis is (`FunctionScope`).
  `evaluation/`: the execution of constant evaluation (`Evaluator`),
  asked by the rules (`rules/expression/constant-expression.h`, which owns
  the diagnostics) and by lowering's fold.
  `statistics.cpp`: `-fcxx-analysis-statistics` (sizes, records, growths,
  the scratch and the heap calls), which `vtest sema2-model` reads.
  `expression-printer.cpp`: expressions and values as clang prints them,
  for a rule's failure (formatting only; the rule keeps the decision).
  `context.scratch`: the rules' temporary lists (`ScratchFrame<T>`).
  The owners of one decision each, holding the context:
  `specializations.h` (a specialization's key, state and explicit
  policy), `function.cpp` (a declared function's properties and
  definition), `class.cpp` (what a layout records of a class, its bases
  and its members), `class-layout.h` (the placement of one class's
  subobjects, by the Itanium ABI in `class-layout.cpp` and by Microsoft's
  in `microsoft-layout.cpp`);
  `encodable.h`, the dependent expressions the mangler encodes, which
  the analysis checks a signature against.
- `storage/`: the model's records; no rule names it, and it names nothing
  of `context/`.  `invariants.cpp`: the handles' and indexes' guarantees
  as compile-time checks.
- `sema2.cpp`: the entry point (`sema2.h`): the rules, then lowering; the
  only file that names both `rules/` and `lower/`.
- `lower/`: the model to code: `Lowering` (function bodies as VIR through
  `codegen/gen.h`), `Mangler` ([abi:mangling]), `BackEnd` (the code
  generator's unit: the only file that names the C front end's symbol
  table).
