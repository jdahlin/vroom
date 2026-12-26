# The C++ parser

`src/frontend/cplusplus/parser/`, used by both analyses.  It turns the tokens of phase 7 into a syntax tree of the
grammar's nonterminals, plus the one piece of semantics the grammar depends on: whether a name is a *type-name*, a
*template-name*, a *namespace-name* or none of them.  Conventions: [PLAN-cxx-spec.md](PLAN-cxx-spec.md).

Left: modules do not parse (the lexer never makes the `module`, `import` and `export` tokens the parser waits for), and
a declaration the parser cannot finish is kept as tokens and reported as unsupported instead of as a syntax error
([TODO.md](../TODO.md), "Review of 2026-12-24").

## Priorities

1. **The standard decides.**  A function implements the productions it
   quotes; a rule that is not grammar (a disambiguation, a "shall") is quoted
   next to the check.  n4861 is the text; a later paper is named where it is
   followed.
2. **clang is an oracle, not a specification.**  It is asked two questions:
   "is this declaration syntactically valid?" and "what does this declarator
   declare?".  Its wording, its recovery and the number of its diagnostics
   are not matched.  Where clang and the standard differ, the standard is
   followed and the case goes into the test's copy in `src/test/cxx/parse/clang` (`/*% differs why=... */` on the line) with the
   paragraph.
3. **Extensions stay apart.**  The parser of the standard's grammar accepts
   no extension.  Each extension is a row of `extensions.inc`, its code
   in `ext/VENDOR/`, entered through one call at the place in the grammar
   where it applies and only when `behavior.has(extension::NAME)`.  The syntax an extension adds
   is explicit, as the standard's is: productions in `ext/grammar.inc`
   (an alternative added to a standard nonterminal, or a nonterminal of the
   extension's own named with its vendor's prefix, `gnu-attribute-list`),
   which the code that parses it cites as `[ext:NAME]` and quotes;
   `vtest --check spec-refs` checks the quotes against the rows and reports which
   rows are quoted.
4. **Designed for speed, tuned later.**  The data layout and interfaces
   are chosen now so that they can be micro-optimized and cached without a
   rewrite (below), but no tuning is done until the whole pipeline runs and
   profiles show where the time goes.  One
   measurement per step (ns per token) so regressions are visible.

## Architecture

### Files

```
src/frontend/cplusplus/
  parser/                not a clause: what every clause's parser uses
    token-stream.cpp     phases 5-7 over the preprocessor, lookahead, marks
    syntax-tree.cpp      nodes, their owner, the dump
    parser.cpp           the parser object, expect/skip, tentative parsing
    declared-names.cpp   the name kinds the grammar needs (below)
  parser/basic/translation-unit.cpp   translation-unit
  parser/declaration/simple-declaration.cpp, decl-specifier.cpp, declarator.cpp, ...
  parser/expression/primary-expression.cpp, postfix-expression.cpp, ...
  parser/statement/, class/, overload/, exception/, template/, module/, ext/
  sema/CLAUSE/NAME.cpp   the analysis of parser/CLAUSE/NAME.cpp's constructs, its own TU
```

One file per subclause that has grammar, as for `lexer/`,
named after the syntax node it parses (`[expr.new]` is
`parser/expression/new-expression.cpp`); a
subclause with rules but no productions (`[dcl.ambig.res]`, `[stmt.ambig]`)
gets a file for its disambiguation (`ambiguity-resolution.cpp`).
Semantic analysis of the same subclause is a separate file and TU under
`sema2/rules/` (`sema2/rules/expression/new-expression.cpp`);
the parser files never include it (`vtest --check layering`).

### Tokens (`parser/token_stream`)

- The tokens come from `src/frontend/pp/` through `TokenStream` (`parser/token-stream.cpp`), converted for phase 7,
  adjacent string literals joined (phase 6).
- Unbounded lookahead over a buffer, `mark()`/`rewind()` for tentative
  parsing, and splitting `>>` (and `>>=`, `>=`) into `>` when a
  template-argument-list ends ([temp.names]/3).
- The parser-phase pragmas the preprocessor passes on are tokens here; they
  are skipped with their line until an extension handles one.

### The syntax tree (`parser/syntax_tree`)

- A node is a nonterminal of the grammar: its kind is the nonterminal's name
  in CamelCase (`SimpleDeclaration`, `PtrDeclarator`), its children are the nonterminals and tokens
  of the alternative that matched, in order, and it knows its source range.
- A production that only passes its operand on makes no node:
  `additive-expression: multiplicative-expression` leaves the
  multiplicative-expression in place.  So `1` is a `literal`, not seventeen
  nested nodes.
- Nodes are immutable after construction and owned by the translation
  unit's tree (one owner, no per-node frees).
- `-fcxx-dump=syntax` prints it as an indented list of nonterminals and
  token spellings: our own format, the snapshot format of the tests.
- Two scaffolding kinds: `unparsed` (a balanced token sequence of a part of the grammar
  that is not written yet) and `erroneous`
  (what was skipped after a syntax error).

### Names the grammar needs (`parser/declared_names`)

The grammar is not context-free: `T * x;`, `T(a);`, `a < b > c;` depend on
what `T` and `a` were declared as.  The parser keeps exactly that:

- scopes that follow the declarative regions that exist syntactically
  (namespace, block, class, function prototype, template parameter:
  [basic.scope]);
- per name its kind: type (*typedef-name*, *class-name*, *enum-name*),
  template (and which kind: class, alias, function, variable, concept),
  namespace (or alias), or other;
- lookup that is [basic.lookup.unqual] and [basic.lookup.qual] cut down to
  these kinds: enclosing scopes, using-directives, qualified names through
  namespaces and classes, base classes when they are not dependent.

No types, no overload sets, no redeclaration checking.  Inside a template a
name that depends on a template parameter is not looked up; `typename` and
`template` say what it is ([temp.res]/2, [temp.names]/4), which is the reason
those keywords exist.  This component is replaced by the real [basic.lookup]
when sema is written; until then it is small and its limits are listed in
the step that hits them.

### Ambiguities

Every disambiguation rule is tentative parsing, as the standard words them
("could possibly be a declaration"): [dcl.ambig.res]/1-3, [stmt.ambig],
[expr.unary.op]/sizeof vs type-id ([dcl.ambig.res]/2), [temp.names]/3
(`<` after a template-name), [temp.res] (`typename`), [class.mem]/complete
-class context (bodies, default arguments, noexcept and default member
initializers are kept as token ranges and parsed at the class's `}`),
[dcl.fct]/trailing return vs abstract declarator.  One file each, with the
standard's examples as the first tests.
