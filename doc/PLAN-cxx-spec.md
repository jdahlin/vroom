# C++ front end: conventions

How the C++ front end (`src/frontend/cplusplus/`) is written against the standard's text.  Phases 1 to 4 are the shared
preprocessor (`src/frontend/pp/`); the state of the rest is in [STATUS.md](STATUS.md).

## Conventions

- **Layout mirrors the standard.**  `src/frontend/cplusplus/<clause>/<stable
  name>.cpp` is one subclause: `lexer/integer-literal.cpp` is `[lex.icon]`.  A clause's
  parser is under `parser/`, its analysis under `sema/` and `sema2/`.  A subclause too small
  for a file goes into its parent's.  Shared declarations: the public
  `src/include/frontend/cplusplus/cplusplus.h`, the internal
  `cplusplus-internal.h`.
- **Names are the standard's terms.**  Types and enumerators
  are CamelCase, functions and variables lower case ([STYLE.md](STYLE.md)).
  clang's names appear only as data (diagnostic ids, `clang_token_name`).
- **Comments cite and quote** (Ladybird style): `[label]/N` is paragraph N of
  `work/spec/cxx-spec/.../label.md`, `[label]/N.M` item M of its list.  A function
  starts with the grammar it implements, copied from the spec (`_opt` for the
  subscript), and quotes the sentence a check enforces next to the check.
  Where clang departs from n4861 (a later paper applied as a DR, an
  extension), the comment says so and names the paper (P1949R7 for
  identifiers, P2290R3 for `\u{}`, P0330R8 for `z`).
- **Extensions are named, gated and kept apart.**  Each one is a row of
  `extensions.inc` (`EXTENSION(name, vendor, reference)`, vendor `gnu`,
  `clang`, `microsoft` or `vcc`, and where that implementation documents
  it); code asks `behavior.has(extension::name)`, so each can be turned off.
  The code is in `ext/VENDOR/` where it can be (`ext/gnu/line-marker.cpp`,
  `ext/clang/feature-checks.cpp`, ...), the standard's file keeping one
  call; a call site, or extension code that cannot move, has the tag
  `[ext.VENDOR]` or `[ext:NAME]` in its comment.  A choice the standard leaves open
  (implementation-defined or undefined behavior) made as clang makes it is
  no extension: its tag is `[impl.clang]`.  `grep -rn '\[ext[.:]'` lists the
  extensions in the code, `grep -rn '\[impl\.'` the choices.
- **No conditional operator.**  `a ? b : c` (and GNU's `a ?: b`) is not
  used in the front end's code: an if/else, a switch, a table or a small
  named helper says the same more plainly.  `vtest --check conditional-operator` holds it.
- **Memory is held by owners** (`src/include/frontend/cplusplus/owned.h`:
  `OwnedArray` (`common/owned-array.h`'s), `OwnedBuffer`, `OwnedString`, RAII): no `free()`,
  `malloc()`, `realloc()` or `strdup()` outside that header.  The pre-commit
  hook `no-raw-allocation` enforces it, and CI runs it on every file.
- **C++23 without exceptions, RTTI or the allocating standard library.**  Only the headers
  `vtest --check std-headers` allows ([RESEARCH-std-freestanding.md](RESEARCH-std-freestanding.md)), no object with a
  static constructor or destructor; the flags are in `src/cmake/flags.cmake`.
- **The ABI is cited as the standard is**: code that implements the Itanium ABI names its section, `[abi:label]`, and
  quotes the grammar it encodes; `vtest --check spec-refs` checks labels and quotes.
- **Data from clang once** (`src/tools/gen-cplusplus-data.py`): the text,
  class and group of every Lex/Common diagnostic, the -W group tree, the
  keyword table with its KEY* conditions (TokenKinds.def), XID_Start and
  XID_Continue (Unicode 16).
- **Phases folded, not materialized**: phases 1 and 2 are read through
  `lexer::peek`/`read` (a fast path for ordinary characters), as
  `[lex.phases]/1`'s footnote allows.
