# Research: tools for the refactorings of PLAN-cxx-style.md

Status: research (2026-11-28).  Which tools carry out the rewrites of
`PLAN-cxx-style.md` (C2-C7) and the file splits of `PLAN-quality.md`, which
we should write, and the frame every rewrite runs in.  Tried on this host
(Debian clang 23.1.6) on small files that reproduce the tree's patterns;
the one run on the tree is the cast pilot in `PLAN-cxx-style.md` section 1.

## 1. The refactorings

| Kind | Examples | Volume |
|---|---|---|
| Expression rewrites | C casts to named casts, `NULL` to `nullptr`, `?:` to `if` | thousands, every file |
| Declaration rewrites | `typedef` to `using`, `enum` to `enum class`, `[[nodiscard]]` | 1,264 typedefs, ~3,000 enumerators |
| Renames | 870 types to CamelCase; `module_x` to `module::x` | every file, through headers |
| Moves | wrap a module in a namespace; split a file; move a declaration to its header | per module |
| Pattern migrations | `malloc`/`free` to `owned.h`; integer indices to distinct types; a macro family to a template | per idiom |
| Clean-ups after the above | includes no longer needed, formatting | every touched file |

## 2. What exists, tried

| Tool | What it does | Result here |
|---|---|---|
| clang-tidy `-fix` (`run-clang-tidy-23`, `clang-apply-replacements-23`) | each check's fix-its, merged across TUs | **use**.  Casts and `nullptr` on `ld/symbol-table-write.cpp`: correct, compiles.  `readability-identifier-naming` renames a struct in its header, every use, and uses through macro *arguments*.  But a name built by `##` from the renamed one changes silently: `VEC(ld_sym)` made `ld_sym_vec`, after the fix `LdSym_vec`, and the file still compiles.  So the `##` macros are reviewed before a rename (120 uses), and the rename commit is checked for new symbols, not only for a clean build |
| clang-query | matchers, interactive and in `.clang-tidy` custom checks | **use** to find and count (no fix-its); the checks of C1 |
| clangd (`clangd-23`) | project-wide rename through its index | usable for one name at a time through an LSP client script; the bulk renames go through clang-tidy instead |
| clang-change-namespace | moves declarations from one namespace to another and fixes references | **no** for C5: from the global namespace (`--old_namespace ''`) it does nothing.  It may help once modules are in namespaces |
| clang-move | moves declarations between files, with their includes | **try** for file splits (STYLE.md "one job per file") |
| clang-include-cleaner, clang-include-fixer | unused and missing includes | **use** after moves; include-cleaner's `--edit` |
| clang-reorder-fields | reorders a struct's fields | **no**: changes layouts, and our layouts are checked against clang's |
| clang-refactor (`local-rename`, `extract`) | rename in one file, extract function | **no**: `local-rename` crashed (in `AtomicChange`) on a three-line file |
| Clang Transformer (`RewriteRule`, LibTooling) | a matcher plus an edit, as a small C++ program; what clang-tidy's own fixes are written with | **use** for our own rewrites (section 3).  Needs `libclang-23-dev` (apt, not installed) |
| ast-grep (`@ast-grep/cli` 0.51 on npm) | tree-sitter patterns with rewrites, YAML rules, very fast | **use** for syntactic rewrites that need no types: `?:` in statement position, call renames that are plain text in the tree.  It has no preprocessor and no types, so its rewrites go through the same checks.  (`sg` on this host is util-linux's, not ast-grep) |
| Comby | structural search and replace, any language | ast-grep does the same with a C++ grammar |
| Coccinelle | semantic patches | the kernel's tool, strong on C; C++ support is partial.  No |
| clang-format (`git clang-format`) | reformat changed lines | **use**, already the pre-commit hook; run after every rewrite |
| LLM, one file at a time | what no rule expresses | **use** for the remainder lists the tools leave, behind section 4's checks |

## 3. What we should write

1. **`compile_commands.json` from the Makefile** (`make -C src
   compile-commands`).  Every clang tool needs it; nothing writes it today
   and `bear` is not installed.  One entry per file of `VCC_UNITY=` (every
   file compiles alone), plus the unity TUs as a second database for checks
   that want the whole module.  Small: the Makefile has the command lines.
2. **`src/tools/refactor/`: Transformer rules**, one file per rewrite, one
   binary.  The first ones:
   - `conditional-to-if`: `x = c ? a : b;`, `return c ? a : b;` and
     `T x = c ? a : b;` to `if`/`else`; any other position listed.
   - `namespace-wrap MODULE`: for C5, what clang-change-namespace does not:
     put a module's declarations in `namespace MODULE`, drop the prefix in
     their names, qualify the uses outside.  The C-ish part (prefix
     stripping by a declared table, STYLE.md's) is ours anyway.
   - `owned-alloc`: `malloc`/`calloc`/`free` pairs to `owned.h`.
   - `index-type NAME`: an integer alias to a distinct type: its
     declarations, then each conversion listed.
3. **`src/scripts/refactor.py`: the frame** (section 4), so a rewrite is one
   command per module.
4. **Later, in vcc**: the C++ front end has the syntax tree, types and
   locations, and the diagnostics engine already carries fix-its (`vcc
   --fix`).  When `v++ --lint` exists (PLAN-cxx-style C8), its rules bring
   their fixes, and the Transformer tools that remain are the reference
   for them, as clang-tidy is for the checks.

## 4. The frame for every rewrite

`src/scripts/refactor.py RULE [--module M] [--check]`:

1. Start from a clean tree; record the base build (`vbench.py mkbase`).
2. Run the tool on the module's files (clang-tidy check, Transformer rule
   or ast-grep rule), then `git clang-format`.
3. Report what the tool could not rewrite (positions, macros) as a list
   for hand work, not a failure.
4. Check: `make vcc` and `make cplusplus-check`; **the defined symbols of
   every object unchanged, unless the rule renames them** (catches the `##`
   drift above); `src/scripts/vcc-same.py --base` byte-identical; `vcc-ctests.py`
   and `vcc-diff.py cmp`; `vbench.py gate` for rewrites in headers.
5. Commit the result with the command line in the message, so that after
   a rebase the commit is redone, not merged.

Rewrites are deterministic, so a rewrite branch conflicting with main is
solved by rerunning it on main.

## Status

Built 2026-11-28 (the database since from main's `make -C src
compile-commands VCC_UNITY=`, `src/tools/compile-commands.py`) and `src/scripts/refactor.py tidy|check` (section 4 with clang-tidy
rules; Transformer and ast-grep rules not yet).  Tried: `modernize-use-nullptr`
on `src/common` (2 files, 4,524 outputs identical, 34 s) and CamelCase
types on `src/utils` (12 renames, symbols equal after the map, 16 s); both
discarded, the rewrites themselves wait for PLAN-cxx-style C2 and C6.

## 5. Order

1. `compile-commands` and `src/scripts/refactor.py` with clang-tidy rules: casts
   and `nullptr` (C2), `using` (C3).
2. `libclang-23-dev` in `.github/ci/setup-debian.sh`; `conditional-to-if` (C4).
3. Review of the `##` macros; `namespace-wrap` per module (C5); the
   CamelCase rename by clang-tidy with the symbol check (C6).
4. ast-grep only where a rule is purely syntactic and a Transformer rule
   is not worth writing.

## Sources

- clang-tidy, clang-query, clang-change-namespace, clang-move,
  clang-include-cleaner: clang.llvm.org/extra/
- Clang Transformer: clang.llvm.org/docs/ClangTransformerTutorial.html
- ast-grep: ast-grep.github.io
- Wright et al., "Large-Scale Automated Refactoring Using ClangMR", ICSM 2013
