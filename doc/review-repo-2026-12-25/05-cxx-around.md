# C++ front end around the analyses — review notes

Review finished (2026-12-25).  Module: `src/frontend/cplusplus/{parser,lexer,intro,ext,pragmas,emit,vir-build,abi,dump,driver,diff}`
and their public headers in `src/include/frontend/cplusplus/`, at 1a884b98a4.

## Coverage
Read in full: `driver/compile.cpp` (1352), `parser/token-stream.cpp` (562),
`lexer/source-files.cpp` (543), `lexer/c-token.cpp` (257),
`abi/itanium/mangling/compression.cpp` (195), `README.md`.
Read in large part: `include/frontend/cplusplus/cplusplus.h` (530-1493 of 1493),
`parse.h` (36-500 and the nesting part, of 2161), `syntax.h` (20-160 of 1655),
`parser/parser.cpp` (1-400 of 892), `parser/declared-names.cpp` (20-210 of 744),
`identifier-table.h` (71).
Sampled (heads, greps, one or two functions): `parser/declaration/declarator.cpp`,
`namespace-definition.cpp`, `pragmas/pragma-directive.cpp`, `vir-build/builtin.cpp`,
`call.cpp`, `synthesized.cpp`, `function-internal.h`, `codegen.h`, `emit/*.cpp`
heads, `abi/names/names.cpp`, `abi/microsoft/mangling.cpp`,
`abi/itanium/mangling/mangling-internal.h`, `sema2/lower/mangling.h` and
`builtin-code.h` (for comparison only), `driver/job.cpp:146-260` (which analysis
runs), `TODO.md:240-310`, `doc/PLAN-pch.md`, `PLAN-robustness.md`.
Not read: `dump/` (3.8k), `diff/`, `intro/` (generated tables), most of
`parser/` clause files (about 17k of 21k), the literal converters in `lexer/`
(pp-number, character/string/floating literal), `emit/definitions.cpp` body,
`emit/vtable-layout.cpp`, `typeinfo*.cpp`, `symbol-visibility.cpp`,
`abi/*/layout.cpp`, most of `abi/itanium/mangling/` (6k), most of `vir-build/`
(about 16k of 18k), `syntax-views.inc` (generated), `owned.h`, `stable-array.h`.
No function-by-function comparison of emit/ against sema2/lower/ was made: the
duplication below is established at file and table level.

## State of the module
The front (lexer phase 7, token stream, parser, tree) is small in state and
sound; the C preprocessor switch left about 2k dead or pragma-only lines, a
second identifier table and a second copy of each token's spelling.  The back
(`emit/`, `vir-build/`, `abi/`, 38k lines, with `dump/` and the prefix half of
`driver/`) is sema1's, is written again in `sema2/lower/`, and is still the
only path for `-g`, C++17 and earlier, Darwin, Windows and shared prefixes.
The longer paragraph is at the end of the file.

## DUPLICATION

### [high] [CONFIRMED at file level] the whole back half exists twice: `emit/` + `vir-build/` + `abi/` (38k lines, sema1) and `sema2/lower/` + `sema2/context/*layout*` (30k lines, sema2)
Which is live where (`src/driver/job.cpp:146-160`): sema2 + `sema2/lower/` only for
C++20 and later, Linux arm64/x86-64, no `-g`, no `-fcxx-prefix=`, no
`-fcxx-dump=`; everything else (C++98-17, `-g`, Darwin, Windows/MSVC, prefixes,
dumps) is sema1 + `emit/` + `vir-build/` + `abi/`.  Nothing in `sema2/` includes
a header of `emit/`, `vir-build/` or `abi/`; the only code both back halves share
is `include/frontend/itanium/writer.h` + `operators.inc` and `codegen/gen.h`.
Rules written twice, by file (sema1 / sema2):
- Itanium mangling: `abi/itanium/mangling/*` (7.3k) / `lower/mangling*.cpp` (4.9k);
  each has its own substitution-candidate record and search
  (`mangling-internal.h:125`, `lower/mangling.h:330`); `builtin-types.inc` is used
  by sema1 only.
- class layout: `abi/itanium/layout.cpp` (997) + `abi/microsoft/layout.cpp` (932)
  / `sema2/context/class-layout.cpp` (687) + `microsoft-layout.cpp` (292).
- vtable layout: `emit/vtable-layout.cpp` (519) + `vtables.cpp` + `virtual-bases.cpp`
  / `lower/vtable-layout.cpp` (546) + `virtual-tables.cpp` (740).
- type_info: `emit/typeinfo.cpp` + `typeinfo-plan.cpp` / `lower/type-information.cpp`
  (the `__fundamental_type_info` rule is in `emit/definitions.cpp:1873`,
  `emit/typeinfo.cpp:196` and `lower/type-information.cpp:122,152`).
- linkage and visibility: `emit/symbol-linkage.cpp`, `symbol-visibility.cpp`,
  `symbol-rules.cpp`, `symbol-attributes.cpp` / `lower/linkage.cpp`, `visibility.cpp`.
- initialization order and guards: `emit/static-storage.cpp`, `initialization.cpp`,
  `definitions.cpp:1722-1742` / `lower/static-storage.cpp`, `thread-storage.cpp`.
- builtins, vectors, atomics, wide integers, inline asm, new/delete:
  `vir-build/{builtin,misc-builtins,integer-builtins,x86-builtins,atomic-builtins,vectors,wide,inline-asm,new-delete}.cpp`
  (7.7k) / `lower/{builtins,x86-builtins,atomic-operations,vectors,wide,wide-builtins,inline-assembly,new-delete}.cpp` (7.4k).
Harm: every ABI fix is made twice or diverges by `-std=`/`-g`/target; `-g`
switches the whole front end, so a debug build is compiled by different rules
(accept/reject set, `__has_*` answers via `cplusplus_feature_checks(uses_sema2)`
at `job.cpp:241`, object code).  KNOWN as migration state
(`doc/PLAN-sema2-migration.md:706-721`); what is worth doing before sema1 dies:
nothing new in `emit/`/`vir-build/`/`abi/`, and the rule tables that are pure
data (below) moved to one place both read.

### [medium] [CONFIRMED] the "front-end-neutral" rule headers were not adopted by the second front end
`src/include/frontend/cplusplus/{vtable-layout,typeinfo-plan,class-struct-plan,call-rules,symbol-rules,symbol-linkage,symbol-visibility,symbol-attributes,definition-policy,nothrow-inference,basic-type,raw-object,constant-data,string-literal-data,c-type-table,c-symbol-table,emission-worklist,emit-unit}.h`
(18 headers) are included only from `emit/` and `vir-build/`.  They were cut out
as "from the analysis alone" units (`doc/PLAN-cxx-emit.md`), but they take
`SemanticAnalysis`/`EntityIndex` (several through the thread-local
`sema::current_analysis()`, `emit/definition-policy.cpp:10,19`,
`emit/call-rules.cpp:21`), so sema2 could not use them and wrote
`lower/vtable-layout.h`, `visibility.h`, `linkage.h` again.  Also a layering
point: AGENTS.md keeps a header only its module uses beside its files.  Fix: none
for sema1 (it goes); move them out of `src/include/` so they go with it and are
not mistaken for the shared layer.

### [medium] [CONFIRMED] three builtin tables/lowerings; vir-build's is a private list of names
`vir-build/function-internal.h:1354-1410`: `library_builtin()` holds about 250
libm names as string arrays in an inline function of a header, searched
linearly; `frontend/c/libbuiltins.inc` (`{"__builtin_ldexp", .lib="ldexp"}`) is
the C front end's table of the same fact.  `vir-build/builtin.cpp:11` (950-line
function) dispatches by `is("__builtin_...")` string compares (83 in that file,
`call.cpp:210-221` more), while sema2 dispatches on `BuiltinId`
(`lower/builtin-code.h`).  The va_list sizes 32/8/24 are literals in
`vir-build/builtin.cpp:89-93`; sema2 has its own (`sema2/context/source.cpp:645`).
Harm: a builtin added to one table is refused or miscalled by the other path.
Fix: sema1 side dies; until then read `libbuiltins.inc` instead of the private list.

### [medium] [CONFIRMED] a second identifier table beside the preprocessor's
`include/frontend/cplusplus/identifier-table.h`: `IdentifierTable` (entries,
spellings, open-addressed slots) numbers identifiers the C preprocessor has
already interned (`common/intern`); `intern_written(id, s, n)` maps pp id to C++
number through a 1024-entry direct-mapped cache (`identifier-table.h:43-49`) and
hashes the spelling again on a miss.  Every identifier is hashed and stored
twice, and a prefix member clones the table (`clone_from`).  Fix: number C++
identifiers by the preprocessor's id (a side array id -> number if density
matters), keep the table only for names the front end makes itself.

### [medium] [CONFIRMED] the phase 1-3 lexer survives only to tokenize `#pragma` text
The C++ preprocessor is gone (`cplusplus.h:1421`: "What the C++ front end keeps
beside the C preprocessor").  `Lexer::next()` has one caller chain left:
`Preprocessor::pragma_text` (`pragmas/pragma-directive.cpp:571-587`) ->
`SourceFiles::next`.  So `lexer/preprocessing-token.cpp` (458),
`translation-phases.cpp` (198), `identifier.cpp` scanning (281), `comment.cpp`
(80), `operator-or-punctuator.cpp` (196), `header-name.cpp` (47),
`simd-search.h` (262) — about 1.5k lines, a second implementation of
`src/frontend/lex/` — lex text the C preprocessor has just lexed as a directive
line.  Fix: have `frontend/pp` hand the pragma's tokens (`pp::CxxToken`s, as
every other token comes) and convert them with `c-token.cpp`; then delete the
files.  Phase 7 (`pp-number.cpp`, `*-literal.cpp`, `token.cpp`, `keyword.cpp`,
about 2.5k lines) is live and is the C++ rules' own; it parallels
`frontend/c/literal.cpp` (not compared).

### [low] [CONFIRMED] KNOWN: two `feature-checks.inc`, the generator writes the unused one
`ext/clang/feature-checks.inc` vs `parser/ext/clang/feature-checks.inc` (included
at `sema/ext/clang/feature-checks.cpp:70`).  TODO.md R24-56.  Related R24-58.

### [low] [CONFIRMED] three copies of the unit set-up in `driver/compile.cpp`
`compile()` (927-1006), `cplusplus_prefix_build` (1118-1190) and
`cplusplus_compile_with_prefix` (1192-1318) each repeat behavior, arguments,
diagnostics, files, options, preprocessor, token stream; the prefix analysis
sequence (`begin_translation_unit` ... `note_prefix_end`, `hide_prefix_files`)
is in both `analyse_translation_unit` (668-683) and `cplusplus_prefix_build`
(1169-1181) with a difference (`note_inert_candidates` only in the second,
freeze only under `VCC_FREEZE_TEST` in the first).  Fix: one `UnitSetup`
constructor and one `analyse_prefix()`.

### [low] [SUSPECTED] pragma semantics in C and C++
`pragmas/pragma-directive.cpp` (589) parses pack, weak, redefine_extname,
visibility, STDC/float_control again beside `frontend/c/pragma.cpp` and
`pragma-weak.cpp`.  Settle by comparing the pack stack rules of both.

## ARCHITECTURE

Largest files (lines), hand-written only:

| file | lines |
|---|---|
| `emit/definitions.cpp` | 2059 |
| `abi/itanium/mangling/expressions-written.cpp` | 1823 |
| `vir-build/function-internal.h` (class `Emitter`, 1018 lines of it, with inline bodies) | 1542 |
| `parser/declaration/decl-specifier.cpp` | 1441 |
| `driver/compile.cpp` | 1352 |
| `vir-build/builtin.cpp` | 1268 |
| `abi/itanium/mangling/mangling-internal.h` (class `ItaniumMangler` 520) | 1227 |
| `vir-build/vectors.cpp` | 1194 |
| `abi/itanium/mangling/types.cpp` | 1101 |
| `vir-build/{calls,declarations,function-body,misc-builtins}.cpp` | 1018-1043 each |
| public: `include/frontend/cplusplus/parse.h` 2161, `syntax.h` 1655, `cplusplus.h` 1493 | |
| generated: `syntax-views.inc` 20584, `lexer/character-names.inc` 4573 | |

Largest functions (lines; first line of the body):

| function | lines |
|---|---|
| `Emitter::builtin` `vir-build/builtin.cpp:11` | 950 |
| `DeclaratorClaims` (class in a header) `dump/declarator-claims.h:46` | 867 |
| `Parser::decl_specifier...` `parser/declaration/decl-specifier.cpp:532` | 462 |
| `Emitter::asm_statement` `vir-build/inline-asm.cpp:141` | 461 |
| `Emitter::statement` `vir-build/statements.cpp:127` | 403 |
| `Emitter::call` `vir-build/call.cpp:43` | 384 |
| `Lexer::analyze_pp_number` `lexer/pp-number.cpp:161` | 338 |
| raw-object bytes `emit/raw-object.cpp:48` | 329 |
| `Emitter::initialize` `vir-build/initialize.cpp:8` | 313 |
| `Lexer::evaluate_c_char` `lexer/character-literal.cpp:63` | 308 |
| `Emitter::address_of` `vir-build/places.cpp:347` | 299 |
| MS layout `abi/microsoft/layout.cpp:310` | 299 |
| `CEmitter::translation_unit` `emit/definitions.cpp:1634` | 280 |
| `Parser::unparsed_declaration` `parser/parser.cpp:532` | 273 |
| `Emitter::conversion` `vir-build/conversions.cpp:8` | 269 |
| `Parser::elaborated_or_class_specifier` `decl-specifier.cpp:1129` | 264 |
| `Lexer::lex` `lexer/preprocessing-token.cpp:169` | 252 |

### [high] [CONFIRMED] which analysis and back half compile a file depends on `-g`, `-std=`, the target and `-fcxx-prefix=`
`src/driver/job.cpp:146-160` (the decision is the driver's, the consequences are
this module's): see the first DUPLICATION item.  `driver/compile.cpp:601-657`
(sema2) and `658-710` (sema1) are two pipelines in one function with different
diagnostics order, error handling and dump support.  KNOWN
(`doc/PLAN-sema2-migration.md:706-721`); listed because it is the reason all of
`emit/`, `vir-build/`, `abi/`, `dump/` and the prefix code in `driver/` cannot be
judged as "legacy": they are the only path for `-g` and for two of four targets.

### [medium] [CONFIRMED] dead remains of the C++ preprocessor, beyond what TODO R24-40 lists
R24-40 names `PreprocessorOptions` and its helpers (`compile.cpp:108-153`,
`890-925`, `428-429`, `1142-1156`, `1245-1251`: all writes, no reader).  Also
without any caller or reader:
- `SourceFiles::open` (both, `lexer/source-files.cpp:339-357`) and with it
  `SourceFile::open`, `map`, `Mapping` (36-137): the front end reads no file.
- `SourceFiles::scratch_text`, `SourceFile::reserve`/`append` (150-174, 359-384).
- `SourceFiles::mark_system_header`, `system_markers`, `SourceFile::add_line_directive`,
  presumed lines; every `if (c_preprocessor)` test (it is always set:
  `TokenStream::read_c_preprocessor`/`share_c_preprocessor`) and the else
  branches of `position`, `in_system_header`, `in_main_file`, `Reporter::place`
  (`compile.cpp:254-269`), `TokenStream::spelled_in_system_header` (409).
- `Lexer::next_allowing_header_name`, `scan_header_name`, `skip_rest_of_plain_line`,
  `SourceFiles::first_character`, `SourceFiles::convert_string_literals`.
- `cplusplus.h`: `MacroDefinition`, `ReplacementElement`, `DynamicMacro`,
  `DirectiveKind`, `StatMemo`, `StatMemoEntry`, `PreprocessorHook` (only fills
  dead options), `PreprocessingTokenKind::Placemarker`,
  `PreprocessingToken::not_replaceable`, `LexerOptions::retain_*`.
- `cplusplus-internal.h:201` `find_directive` and `:212` `string_literal_of`:
  declared, defined nowhere.
- `TokenStream::make_more` (a one-line forwarder to `make_more_c`).
- comments naming files that are gone: `pragma-directive.cpp:11`
  (`ext/gnu/pragmas.cpp`), `vir-build/codegen.h:10-13` (a fallback to "its C
  lowering", `-fvir-cxx`), `emit-unit.h:4` ("lower.h").
Fix: delete; about 600 lines here plus the 1.5k of the pragma lexer above.

### [medium] [CONFIRMED] with a shared prefix the unit's diagnostics take another path
`driver/compile.cpp:1310-1315`: `cplusplus_compile_with_prefix` renders the
prefix's and the unit's messages with `diagnostics.render` to `errfd`, while
`compile()` gives them to the toolchain's engine (`Reporter::messages`, 1002),
and refusals inside the same unit still go through the engine
(`report_failure`, 284).  Harm: under `vbuild --shared-prefix` a C++ unit's
warnings and errors skip `-fdiagnostics-style`, JSON/SARIF/HTML outputs and the
engine's counts, and come in two formats in one compile; the prefix's messages
are printed again for every member.  Fix: `Reporter(p, files).messages(...)`
there too.

### [medium] [CONFIRMED] Microsoft-ABI target: symbols fall back to Itanium names silently
`abi/names/names.cpp:13-22`: for `microsoft_abi`, special members never ask the
Microsoft mangler and anything it refuses is named by `itanium_symbol_name`.
The object links only against other vcc objects.  Against the rule "what is not
handled is an error with the reason".  sema2 does the same, KNOWN
(`doc/PLAN-sema2-migration.md:640,712`); for sema1 not recorded.  Fix: refuse
(LoweringFailure) when the Microsoft mangler has no rule.

### [medium] [CONFIRMED] `emit/` recomputes what the analysis decided
- `emit/definitions.cpp:1747-1783`: which entities the code names outside
  unevaluated operands (`named_entities`) is rebuilt by two passes over every
  semantic node of the unit with a byte array per node, by the heuristic "a
  node that is no operand of another is a root".  The analysis knows at each
  id-expression whether it is in an unevaluated operand ([basic.def.odr]).
  Fix: an `odr_used` bit set where the name is bound.
- `emit/definitions.cpp:1700-1707`: whether a declared function can be named is
  found by mangling it into a throw-away buffer with
  `analysis.number_closures` switched off and on by hand around the call (the
  emitter writing analysis state), then `symbol()` mangles it again.
- `emit/psabi.cpp:12-30`: finds a declaration's type-specifier token by
  comparing token spellings with a list of specifier names ("inline",
  "static", ...); the parser's `DeclSpecifierFacts`/syntax node has it.
- `emit/definitions.cpp:1727-1742`: the defining declaration of each variable
  (initialization order) is rediscovered from `declared_names` and node
  positions.
All sema1-only; do not port the pattern.

### [low] [CONFIRMED] every function with a conditional temporary is built twice
`vir-build/synthesized.cpp:324-334, 349-363`: `Emitter::build` runs, and if it
set `needs_flags` (`calls.cpp:351`) the whole function is built again by a new
`Emitter(request, true)`.  A full second lowering to learn one bit.  Fix: emit
the flag clears into the entry block afterwards (the builder can insert), or
decide `needs_flags` in the analysis.  Dies with sema1.

### [low] [CONFIRMED] parser keeps its own lookup with a depth bound of 16
`parser/declared-names.cpp:101,123`: the grammar's name classification searches
bases and using-directives recursively, cycles cut by `depth > 16`, misses
memoized per region and lookup (`missed`, mutable in a const function).  A name
declared 17 regions away is "not declared" without a diagnostic and the
declaration parses as something else (see BUGS).  Fix: the memo already marks
visited regions per lookup; use it as the cycle guard and drop the bound.

### [low] [CONFIRMED] test aid read from the environment in the driver path
`driver/compile.cpp:679`: `getenv("VCC_FREEZE_TEST")` changes what is frozen and
write-protected.  KNOWN in general (TODO R24-65).

### [low] AGENTS.md is stale for this module
It describes `frontend/cplusplus/lower/` (now `emit/` + `vir-build/`, and
`sema2/lower/`), `bench/cxx-layering.py` (now `vtest --check cxx-layering`),
and does not mention `sema2/`, `dump/`, `driver/`, `intro/`, `diff/`, `pragmas/`.
`README.md` here says `sema/` is "the default"; for C++20 on Linux without `-g`
it is not (`job.cpp:149`).

### No project hard-coding found
Grep for project, library and macro names (`stockfish`, `skia`, `SK_`, `v8`,
`_LIBCPP`, `absl`, `nlohmann`, `boost`, `HWY_`, ...) over the eleven directories
finds comments only (examples of where a construct occurs).  Names compared as
strings are ABI or language names: `basic_string`/`allocator`/`char_traits`
(`compression.cpp:53-84`, the ABI's abbreviations),
`__cxxabiv1::__fundamental_type_info` (`definitions.cpp:1874`),
`__builtin_va_list`, `__type_pack_element` (`parser.cpp:136-161`).

## OWNERSHIP

### [medium] [SUSPECTED] a kept prefix's preprocessor options live in a `static thread_local`
`driver/compile.cpp:1320-1329`: `cplusplus_prefix_keep_context` copies the job's
options into `static thread_local pp::Opts kept` and `pp::options_restore`
stores that address in the prefix's context
(`frontend/pp/translation-unit.cpp:337-340`: `p->options = o`).  A second
prefix kept by the same thread overwrites the first one's options; a prefix
used or destroyed (`pp::pp_close`, 1341) after its building thread has exited
reads freed thread storage.  Settles it: whether `bin/vbuild/prefix.cpp` keeps
more than one prefix per thread or builds on a pool thread that can end, and
what `prefix_share`/`pp_close` read of `options`.  Fix: the options are a
member of `CplusplusPrefix` (which owns the context anyway).

### [medium] [CONFIRMED] prefix sharing is a hand-kept field list in six classes
`TokenStream::share_from` (`token-stream.cpp:524-560`, 33 fields),
`SourceFiles::share_from` (`source-files.cpp:280-317`, 24), `SyntaxTree::share_from`
(`parse.h:465-474`), `Parser::share_from` (`parse.h:1250-`), `DeclaredNames`,
`Lexer::share_from`, plus sema's.  A field added to any of them and not to its
list is silently default in every member unit of a prefix; nothing checks it,
and the prefix path is sema1-only, so the default test runs (sema2) do not
exercise it.  Fix: group the shared state of each class in one struct with a
defaulted copy (`clone_from` per member array via one template), so the
compiler enumerates the fields.

### [medium] [CONFIRMED] the ambient analysis and syntax context are thread-locals saved and restored by hand
`syntax.h:69` (`syntax_ambient`, with raw `nodes`/`child_lists` pointers into
arrays that grow: `SyntaxContext` 52-65, refreshed by `tree_grew()`,
`compile.cpp:450-454` nulls it by hand around a parse) and
`sema::AnalysisBoundary` (`compile.cpp:661,1168,1280`;
`cplusplus_analysis_binding_save/restore`, 1344-1352, which `driver/job.cpp:1220-1259`
calls around nested jobs).  `emit/` reads the analysis through it
(`definition-policy.cpp:10`).  sema2 uses `syntax_ambient` too
(`sema2/sema2.cpp:82`, `rules/template/template-arguments.cpp:782`) although its
stated style is no thread-locals.  Harm: an in-process nested compile (vbuild,
batch) depends on every entry point restoring both; views stored in records
are only as valid as the last `tree_grew`.

### [low] [CONFIRMED] answers that are pointers into reused or growing storage
- `TokenStream::pieces` (`token-stream.cpp:342-356`) returns a pointer into a
  ring of four `rebuilt` tokens; a fifth call overwrites the first answer.
- `IdentifierTable::spelling` (`identifier-table.h:51-55`): "good until the
  next intern" (a pointer into `spellings`, which grows).
- `Lexer::value_of` returns a reference into `values`, "until the next convert".
- `TokenStream::resume` (`token-stream.cpp:98-122`) un-appends the end-of-file
  token from five parallel arrays by hand.
Fix for the first three: return by value / index (the records are 40, 16 and
88 bytes) or a `string_view` documented per call site is not enough: these are
used across calls in the analyses.

### [low] [CONFIRMED] `CplusplusPrefix::analysis` is a raw pointer with a hand-written destructor
`compile.cpp:1061, 1088-1094, 1160-1167`: `heap_malloc` + placement new +
explicit destructor call, beside `OwnedObject<>` members that do exactly this.
Fix: `Optional`/late-constructed `OwnedObject<SemanticAnalysis>`.

## PERF

### [medium] [CONFIRMED mechanism, cost SUSPECTED] every `#pragma` makes a source file entry of its own
`pragmas/pragma-directive.cpp:571-587` -> `SourceFiles::add_text`
(`source-files.cpp:386-396`): per pragma a new `Entry` (a whole `Lexer` with
three `OwnedArray`s, a `SourceFile`), a heap string "<scratch space>", a copy
of the text with 64 bytes of padding, a line-start array, a `bases` element, and
a temporary `OwnedArray<PreprocessingToken>`; none is released before the unit
ends, and each lengthens `SourceFiles::find`'s search.  n is the number of
pragma lines the C preprocessor passes on (`TokenStream::read_c`, 153-169): a
libc++ or MinGW unit has thousands (`system_header`, `push_macro`/`pop_macro`,
`pack(push/pop)`, `clang diagnostic`).  The pooled `scratch_text` written for
this is unused.  Fix: one scratch entry (or no entry: tokens from the
preprocessor, see DUPLICATION).  Settles the cost: count `add_text` calls on
one libc++ unit.

### [medium] [CONFIRMED mechanism] sema1 makes and mangles a symbol for every namespace-scope function and variable declared, used or not
`emit/definitions.cpp:1649-1721`: the loop over `analysis.declared_names`
calls `symbol()` for each (and for undefined or instantiated ones mangles twice,
1700-1707).  n is every declaration of every included header (10^4-10^5 for a
standard-library unit); clang names only what is emitted or referenced.  With a
prefix this is skipped for prefix entities (`prefix_lazy`, 1661), which shows
the lazy form works.  Fix: make it the rule without a prefix too.  sema1-only.

### [low] [CONFIRMED] KNOWN: pragma state lookups scan from the start
`token-stream.cpp:28-46, 78-96` (`layout_pragma_at`, `target_pragma_at`,
`symbol_pragmas_before`, `floating_pragma_at`); TODO R24-39.  Also
`visibility_pragma_at` (67-69) scans all `attributed_namespaces` per call when a
visibility pragma is in effect: n is every `namespace std
__attribute__((visibility))` re-opening of the unit.

### [low] [CONFIRMED] substitution lookup is linear per component in both manglers
`abi/itanium/mangling/compression.cpp:101-116, 184-193` (and
`same_candidate` walks pointer chains per candidate); sema2's `candidates` is an
array too (`lower/mangling.h:330`).  n is the candidates of one symbol: tens
normally, hundreds to thousands for expression-template symbols, so quadratic
per symbol.  Fix: a small hash by type/entity index once n > 16.

### [low] [SUSPECTED] `TokenStream::identifier` on a prefix token scans the names given since the freeze
`token-stream.cpp:479-488`: for `i < frozen_tokens` every call walks
`named[frozen_named..]` backwards (operator-function names of the member unit).
n is small in ordinary code, but the call is among the hottest of the front
end, and template instantiation reads prefix tokens.  Settle with a count of
`named` on a unit with many operator declarations.

### [low] [CONFIRMED] builtin dispatch by string in vir-build
See DUPLICATION; each builtin call runs a cascade of family functions and
`library_builtin`'s three linear lists (`function-internal.h:1402-1410`).
n is builtin calls per unit (thousands in SIMD code).  sema1-only.

## MEMORY

### Records (counted from the declarations)
- `Token`: 16 bytes, asserted (`cplusplus.h:717-780`): bit-fields, location,
  identifier/value index.  Kept for the whole unit in a `StableArray`
  (shared with a prefix by `share_base`).
- per token besides: its spelling copied into `TokenStream::c_spellings` plus a
  4-byte end offset (`parse.h:236-238`, `token-stream.cpp:172-191`) — a copy of
  text the preprocessor still holds — and one `SyntaxChild` (4 bytes) in the
  tree.  About 16 + 4 + 5 + 4 = 29 bytes per token before nodes.
- `PreprocessingToken`: 40 bytes (`cplusplus.h:578-611`); kept only for
  multi-piece string literals, where every piece stores the same rebuilt record
  (`token-stream.cpp:294-303`): 40 bytes per piece carrying one count.
- `SyntaxNode`: 20 bytes (kind 2, facts 2, first_child 4, child_count 4,
  first_token 4, end_token 4; `parse.h:380-387`) + 4 per child.  Nodes of
  failed tentative parses are truncated (`SyntaxTree::truncate`), so nothing
  leaks there.  Never released before the unit ends (both analyses read it).
- `LiteralValue`: 88 bytes (`cplusplus.h:691-714`), one per integer, character,
  floating, boolean and string literal (`integer-literal.cpp:111`,
  `token.cpp:125,144`).
- string literals: `Lexer::code_units` is `OwnedArray<uint32_t>`
  (`cplusplus.h:943`): 4 bytes per character of every narrow string literal.
- `IdentifierTable::Entry` 12 bytes + spelling + slot 4.
- `SourceFiles::Entry`: one `Lexer` each (about 200 bytes with
  `keyword_by_identifier`, `code_units`, `values`) — see the pragma finding.

### [medium] [CONFIRMED] 88-byte `LiteralValue` for every `0`, `1` and `true`
The comment says "few of a translation unit's tokens have one"; integer and
boolean literals are several percent of tokens, and each takes 88 bytes of
which 8 are used.  Fix: an integer that fits 32 bits goes in the token's
`value_index` union with a flag bit (`value_known` exists); split the
long-double fields (48 bytes) into their own array.

### [low] [CONFIRMED] narrow string literals stored as 32-bit code units
`cplusplus.h:907-920, 943`.  A unit with large string tables (generated data,
embedded resources) pays 4x.  Fix: store by code-unit width of the literal's
encoding prefix.

### [low] [CONFIRMED] token spellings kept twice
`c_spellings` (above).  It exists because the preprocessor's temporary text is
released per token (`pp::temporary_hold`, `token-stream.cpp:250-252`); for
tokens whose text is the source file's (`PpTokenFlagSourceText`), location and
extent already name it.  Fix: keep a spelling only for made tokens (pasted,
stringized, spliced).

### [low] [CONFIRMED] KNOWN direction: parser recursion is bounded only on the expression/statement/initializer/template-argument paths
`Parser::nesting_within_limit` (limit 1024, `parse.h:1442-1466`,
`parser.cpp:364`) is asked in `template-id.cpp:259`, `initializer.cpp:114`,
`unary-expression.cpp:126,147`, `cast-expression.cpp:25`,
`assignment-expression.cpp:75`, `statement.cpp:147`.  Not asked:
`ptr_declarator`/`noptr_declarator` (`declarator.cpp:195-240, 339`: one frame
pair per `*` and per `(`), `namespace_definition` -> `declaration_seq`
(`namespace-definition.cpp:126`), nested class-specifiers, linkage
specifications, nested-name-specifiers.  `int ****...x;` with enough stars, or
deeply nested `namespace a{`, overflows the stack.  No stack guard
(`port/stack-guard.h`) is used anywhere in `parser/`.
`doc/PLAN-robustness.md:92-103` has the rule as a proposal.  Fix: take a
`NestingLevel` in `ptr_declarator` and `declaration_seq`.

## BUGS

### [low] [SUSPECTED] a type-name more than 16 regions away is not found by the parser
`parser/declared-names.cpp:123`: see ARCHITECTURE.  A member typedef of the
17th base of a non-template class chain, used unqualified in the most derived
class, is classified `NotDeclared`; the declaration then parses as an
expression or is kept as tokens.  Settle with such a chain (generated).

### [low] [CONFIRMED] Microsoft ABI objects carry Itanium names for what the Microsoft mangler lacks
`abi/names/names.cpp:13-22`; see ARCHITECTURE.

### [low] [SUSPECTED] `cplusplus_compile_with_prefix` accepts `-fcxx-dump=`
`compile.cpp:1229`: the request is parsed and then ignored on this path, where
`compile()` (963-966) refuses the combination.  Settle: does the driver ever
pass a dump request with `env->cxx_prefix` set (`job.cpp:155` makes it sema1,
`job.cpp:522` takes this path).

## Summary (state of the module, long form)
The front of the module is in good shape and small in state: the token is 16
bytes, the tree node 20, both asserted or easily counted; tentative parses give
their nodes back; there are two thread-locals in all; no project is hard-coded.
The stated direction "the C++ front end uses the C preprocessor" is done for
macro expansion and includes, and left behind about 2k lines that nothing
calls or that serve only to re-lex `#pragma` lines, a second identifier table,
and a second copy of every token's spelling.  The back of the module (`emit/`,
`vir-build/`, `abi/`, 38k lines, plus `dump/` and the prefix half of `driver/`)
is the first analysis's and is written a second time in `sema2/lower/`; it is
not legacy in practice, because `-g`, C++17 and earlier, Darwin, Windows and
every shared prefix still go through it, and it carries downstream
recomputation (odr-use, defining declaration, mangle-to-probe, build-twice)
that the rewrite should not inherit.  The largest risk for a long-lived
process is the prefix machinery: hand-kept `share_from` lists, a kept context
pointing at thread-local options, and a separate diagnostics path.
