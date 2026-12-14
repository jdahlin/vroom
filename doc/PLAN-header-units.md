# PLAN-header-units: each header analysed once per build, shared by every TU

> A record of an exploration (2026-11-30).  Header units, the thread design
> and the `VCC_*`/`VPP_*` variables below are prototypes on a local branch,
> not in the tree.  In the tree: the fork batch (now `vbuild --prefix-server`), its huge
> pages and its children that free nothing, and lazy lowering with a prefix
> (`-fno-cxx-prefix-lazy`).  Early instantiation of the project's templates
> and the candidate list are not.

Status: HU0 done for questions 1-2, HU1 built opt-in (2026-11-30); steps HU0-HU7.  Part of
`PLAN-build.md` step B5 (vbuild's shared state), chosen by the user over the
prefix fork of `PLAN-cxx-snapshot.md` (CS2-CS6).  Update a step's status in
section 5.

## 1. Why header units, and not a prefix

`bench/build/tu-overlap.py --units` (PLAN-build.md, Measurements) splits each
TU's preprocessed text into what it shares with other TUs, and with what
certainty:

| | prefix (vccd's snapshots) | header units | certain in all | work if shared |
|---|---|---|---|---|
| Stockfish, 23 TUs | 0.4% | 66.8% | 67.1% | 3.0x less |
| V8, 60 TUs | 17.9% | 54.5% or more | 72.4% | 3.6x less |

A *header unit* there is an `#include` whose expansion in the TU is the
header's standalone expansion (`#include "H"` alone, same options) less
nested headers the TU had already, at file scope, and which parses alone.
Prefix sharing needs two TUs to agree from their first token; idiomatic C++
(own header first) never does.  The prefix fork of PLAN-cxx-snapshot gets
around that by forcing one prefix on every TU, which gives the TU
`-include` meaning (headers it never included become visible); making that
transparent needs CS9, which is not built.  Header units keep each TU's own
include structure: the TU gets exactly the headers it includes.

What header units do not remove: the TU's own text, the instantiations its
code asks for, lowering and code generation.  PLAN-cxx-snapshot section 3.3
measured those on Stockfish: 3.9G for the `.cpp` files, 11.5G for lowering
and code generation, against 82.4G in all today; header units go after the
rest (the headers' preprocessing, parsing and analysis, and the
instantiations that depend only on headers).

## 2. What a header unit is here

- **Key:** (header file identity and contents, the job's options less its
  files, the values of the header's *macro inputs*).  Macro inputs are the
  macros the header's preprocessing tests or expands (`#if`, `#ifdef`,
  `defined`, expansion) that it did not define itself before the use; their
  values are compared at the `#include` in the TU.  Equal inputs mean equal
  expansion, less the nested headers the TU already has (guards): this is
  the runtime form of tu-overlap's check.
- **Content:** what the header's own text contributes: its tokens, its
  macros (exported, as textual inclusion does), its declarations and their
  analysis.  Nested headers are *other units it depends on*, not part of it:
  a unit is per header file, not per closure, so every entity exists in
  exactly one unit and composing units needs no merging of duplicate
  declarations (clang's local-submodule-visibility model, not its
  merge-redeclarations machinery that `doc/RESEARCH-compile-server.md` calls
  its most bug-prone).
- **Context:** a unit is analysed with the units of its own nested includes
  visible, in their order: the context it has standalone.  In a TU, more may
  be visible before it (other headers, the TU's own declarations).  That
  difference is the only way a unit can mean something else in the TU than
  textual inclusion would (an overload or specialization the TU declared
  earlier winning in the header's non-template code).  Each unit records the
  names its analysis looked up in an enclosing namespace scope (unqualified,
  qualified into a namespace, ADL's associated namespaces, the
  specializations it selected); when the TU composes the unit, a name of that
  set that has a declaration visible in the TU but not in the unit's context
  sends the unit back to textual inclusion (step HU5).  Detection that misses
  a path degrades to "this unit's meaning differs", so HU5 is validated on
  real projects against textual inclusion.
- **Variants:** the same header with other macro inputs is another unit.  A
  TU uses one variant of a header (guards), so variants never meet in one TU.
- **Fallback:** anything a unit cannot be (macro inputs differ from every
  cached variant and the budget says no new one, an include inside a block,
  a pragma state open at the include, a header that does not parse alone, a
  lookup conflict) is included textually, as today.  Fallback is per
  include, and everything after a fallback still composes units whose
  checks pass.

## 3. What the front end stores today, and what must change

From PLAN-cxx-snapshot section 2.3 (the inventory, read at 122c00874):

| state | today | for units |
|---|---|---|
| tokens, source files | per TU arrays, 32-bit locations in one space per TU | per unit token array and its file; a TU sees a unit's tokens through a (unit, index) reference or a location range assigned when composed |
| macros, identifiers | one table per TU; identifier numbers used by every phase | identifiers interned build-wide (one table shared by threads, as `vintern`); a unit's macros exported into the TU's macro table when composed (copy of the definitions, small) |
| parser's names, syntax tree | per TU; parse depends on which names are types and templates | per unit tree; the unit parses with its context's names (as analysis does) |
| types | hash-consed per TU | hash-consed build-wide (immutable records, a concurrent table), or per unit with a canonicalization map at compose time |
| entities (456 bytes each, the largest array) | written in place by nearly every rule: `defined`, completion, redeclaration chains | immutable after the unit is analysed; per-TU facts (a class completed later, a member definition needed, a redeclaration in the TU) in a TU overlay keyed by entity |
| `record_chains`, `mutable` caches | brought up to date by `const` readers | forced when a unit is frozen, so readers on many threads never write |
| instantiations | per TU; most of a TU's cost after its headers | a build-wide cache of specializations whose template and arguments come from units only (TU-independent by construction); the rest per TU |
| deferred end-of-TU work | drained once per TU | a unit keeps its pending work as data; each TU drains what its uses need (as the prefix does, PLAN-cxx-snapshot 3.3) |

Indices: today every reference is a 32-bit index into one per-TU array.  The
plan keeps 32-bit indices and gives each layer a range: unit layers are
numbered once per build, and a TU's own records start above the largest
unit's.  A reference is then valid in every TU that composes the unit.  This
is the refactor at the centre of the plan (HU3).

## 4. Questions answered by measurement first

1. How many distinct macro-input sets does each header have across a build?
   (If most headers have one, the key is cheap and variants rare.)
2. What share of a TU's front-end instructions is preprocessing and lexing,
   parsing, analysis of header declarations, header-only instantiations,
   and the TU's own work?  (Bounds each step's gain; the snapshot plan has
   Stockfish's whole-TU numbers.)
3. How large is a unit frozen (entities, types, tokens), and the sum over
   the units a V8 TU composes (memory budget, PLAN-build's store)?
4. How often would HU5's lookup check fire on Stockfish, json and V8?

## 5. Steps

### HU0. Measurements.  Status: done for questions 1 and 2 (2026-11-30).
`vpp -fsyntax-only -fcxx-dump=header-inputs FILE`: per header file entered,
when it ends, the macros its own text read that were defined before it was
entered (`name=HASH`, FNV-1a of the definition's `-dM` line) and the names it
tested with `#ifdef`/`#ifndef`/`defined` while undefined (`name=-`).  A
nested header's reads are not the enclosing header's: it is a unit of its
own.  Dynamic macros are valued, not hashed: `__FILE__` is the header's
name as found (it differs with the including directory: boringssl's
`bio/../mem_internal.h` and `buf/../mem_internal.h`), `__INCLUDE_LEVEL__`
the depth; `__COUNTER__`, `__BASE_FILE__`, `__TIMESTAMP__` mark the header
never shareable (`!`); the `__has_*` builtins (`?`) answer per option set,
so such a header's key includes the job's options.  The hook is one null
test per macro read when the dump is off.

`bench/build/tu-overlap.py --inputs` groups them over a build and checks the
key against clang's expansions: equal (header, inputs) must give equal own
text (the header's lines less its nested headers').

| | header files | instances | 1 variant | 2 | 3 | 4+ | own text reusable by key | wrong keys |
|---|---|---|---|---|---|---|---|---|
| Stockfish, 23 TUs | 843 | 22664 | 784 | 49 | 3 | 7 | 92.3% | 0 |
| V8, 60 TUs | 2549 | 112832 | 1395 | 149 | 31 | 974 | 83.6% | 0 |

V8's many variants are headers that ask `__has_attribute`-style builtins,
keyed by the whole option set (V8's targets differ in options that do not
change those answers); recording each builtin's argument and answer as the
input instead would bring V8 near the 93.9% that keys without options give
(that run had 8 wrong keys: 3 from options, 5 from `__FILE__`, both fixed as
above).  No instance in either build read `__COUNTER__`, `__BASE_FILE__` or
`__TIMESTAMP__`.

Question 2, first numbers (instructions, `perf stat`, Stockfish, -O2):
preprocessing alone (`-fcxx-dump=preprocessed`) 1.07G of a TU's 2.79G
(uci.cpp; search.cpp 1.10 of 2.85, tt.cpp 1.06 of 2.76): about 38%, so
HU1's ceiling is about a third of the front end.  (`-c` measured the same
instructions as `-fsyntax-only` here: to be explained before the next
measurement.)

### HU1. Preprocessed header units.  Status: built (2026-11-30), opt-in `-fcxx-header-units`.
A header's preprocessing done once per (file, options, inputs) per process
and replayed in every later translation unit that includes it with the same
inputs; parser and analysis see the same token stream.  Code:
`src/frontend/cplusplus/preprocessor/header-units.{h,cpp}` (what a unit is,
the recording, the process-wide registry, the replay), hooks in
`include-directive.cpp` (the tail of `#include` is `include_found`, which a
replay calls for a nested `#include`), `preprocessing-file.cpp` (`next()`
replays; `read_file_token` never reads a replayed file's text),
`macro-replacement.cpp`, `rescanning.cpp`, `if-section.cpp`, the pragma
files and `driver/compile.cpp` (the option and the key).

What a unit holds and how each piece is replayed:
- **Tokens:** phase 4's, with locations as (file, offset) and identifiers
  by spelling.  A file is the unit's own, another header a macro came from
  (found in the replaying TU by device and inode through an index), the
  predefines (by name, size and text hash) or a scratch file the unit made
  (made again by the replay, same text, same order).
- **Identifiers** are looked up again in the order and at the points the
  recording looked them up, so a replayed TU numbers its identifiers exactly
  as preprocessing the file would.
- **Directives:** `#define` and `#undef` replayed into the TU's table;
  nested `#include` as written (the header-name), searched again from the
  replaying TU (a quoted name is found next to the including file, whose
  name may differ) and entered, skipped or replayed by the TU's own state;
  `#pragma once`, `GCC system_header`, `push_macro`/`pop_macro` as events;
  every other pragma (`clang attribute`, `clang diagnostic`, ...) recorded
  as tokens and executed again at the same point.
- **Inputs:** the macros the header's own text read that were defined
  before it (definition text *and* its place: two files define
  `__FD_SETSIZE` alike, and a replayed token is spelled in the file the TU
  has it from), names read or tested while undefined (they must still not be
  macros), `__FILE__` (the name as found) and `__INCLUDE_LEVEL__`.  A
  `#define` or `#undef` of a name defined before is an input too.
- **The pending flags** of a macro replaced by nothing before a token
  (`next()`'s rule): recorded at the start and after each nested
  `#include` whether the next token read drops them (read from the file at
  a line's start), and a recording whose token would take outside flags is
  not a unit; a replay with flags pending starts only where they are
  dropped.
- **Not a unit:** a diagnostic that reaches the user (an ignored one is the
  same with the same options; none is tried while a `#pragma diagnostic` is
  in effect), `#line`, line markers, `#error`, `#warning`, `#ident`,
  `#embed`, `__COUNTER__`, `__BASE_FILE__`, `__TIMESTAMP__`, a macro
  invocation that reads past the file's end, `#pragma GCC poison` in the TU.
- **Key:** device, inode, size, mtime, and a hash of the job's front-end
  arguments, target, edition and directory.  Not the macros (`-D`, `-U`,
  the predefines: a header's are its inputs; a unit whose tokens point into
  `<built-in>` or `<command line>` replays only where that text is the
  same) nor the whole search path: like the C preprocessor's header cache
  (`src/frontend/pp/header-cache-key.cpp`), a unit records how many leading
  search directories its lookups depended on (all of them for a failed
  one) and matches TUs whose search path starts with the same ones.

Verified (2026-11-30), `bench/build/header-units.py` (each TU's
`-fcxx-dump=tokens`: kinds, spellings, locations, spelling locations,
flags; all TUs in one `vpp --batch` process with and without the option,
several rounds):
- Stockfish, 23 TUs, 2 rounds, `-j 6`: 0 of 46 dumps differ; 1268 units,
  36330 replays, 22.7 M tokens replayed.
- V8, 24 TUs sampled from `src/` with `tokens`, 120 with `preprocessed`:
  0 differ; 151 M tokens replayed in the 120.  (V8's token dumps are about
  300 MB each: the harness writes to `build/header-units/`, not tmpfs.)
- Under TSan (`build/linux/src-tsan/vpp`, 6 threads, Stockfish twice): no
  report, 0 of 46 differ.
- With the option off (the default): `vtest suite cxx-run` 7780/7780,
  `bench/cxx-sema.py --check` unchanged, `bench/vcc-ctests.py` 2224/2224,
  `vtest suite diag` 240/240, `make cplusplus-check`.

Measured (instructions, `perf stat`, preprocessing every TU once in one
process, `-fcxx-dump=definitions`):

| | without | with units | |
|---|---|---|---|
| Stockfish, 23 TUs | 18.90G | 6.35G | 3.0x less |
| V8, 60 TUs sampled across its targets | 131.00G | 66.32G | 2.0x less |

V8's sample mixes many targets (other options: other keys); a whole build
shares more.  What a replay still costs: the file is opened and its lines
indexed (`source_file::index_lines`), the inputs are checked per
`#include`, and the predefines are found by text hash.

Found on the way: `src/test/cxx/run/instantiation-depth-1000.cpp` had less
than 5 levels of margin on an 8 MB main stack (main refuses at 1005), so any
change of inlining in the `cplusplus` unity module could fail it; vpp now
runs its job on a thread with a 64 MB stack (vbuild's compile threads have
16 MB, vccd's workers 16 MB).

Not yet: on by default (an off switch stays: own optimization), the units
shared in vbuild's in-process compiles (HU7; `vpp --batch` already shares
them), reuse of the file text itself (`index_lines`), TSan run of the
the `__has_*` answers as inputs instead of the options.

### Measurements for HU2-HU4 (2026-11-30)

The user asked for measurements before any redesign of the analysis, and a
design that changes sema as little as possible and serves both standalone
`vpp` and vbuild's in-process compiles (units shared by threads).

**Where a TU's work goes** (Stockfish, the 22 TUs that compile, instructions,
one `vpp --batch` process; each phase measured by stopping after it):

| phase | full TUs | the TUs' `#include` lines only | the main files' own |
|---|---|---|---|
| preprocessing | 18.07G | 18.13G | ~0 |
| + parsing | 36.97G | 37.04G | ~0 |
| + analysis (incl. end-of-TU instantiation) | 60.64G | 57.59G | 3.0G |
| + lowering, code (-O2) | 68.19G | 60.29G | 7.9G |

**84% of all work is headers**: 18G preprocessing, 19G parsing, 21G
analysis.  The main files' own analysis, with the instantiations their code
asks for, is 3.0G; their lowering and code 4.9G.  A profile with frame
pointers (`make ... OUT=../build/linux/src-prof VCC_OPT="-O3 -march=native
-fno-omit-frame-pointer -mno-omit-leaf-frame-pointer -g" VCC_LTO=`) of the
same build: analysis 46.5% inclusive, of it function bodies 25% and
`instantiate_pending` 17.9%; parsing 37.5%, of it the token stream's
`make_more` 22.9% and the preprocessor 16.2%.

**Prefix sharing, relaxed**: the shared prefix of the preprocessed text with
line markers and include guards' empty `#define`s left out (what a snapshot
of the whole analysis could share if it patched those) is 9.3%, against
0.4% exact: each TU's own header includes other system headers first, and
the streams part after one to two thousand tokens.  Whole-state snapshots
(PLAN-cxx-snapshot's prefix, a trie of prefixes, a relaxed one) cannot get
at the 73% the headers share; only sharing per header can.

**What that means for the design** (to decide with the user):
- Preprocessing (HU1) is done: 3x on Stockfish.  Parsing is the next
  largest and the easiest: a header's syntax tree depends on its tokens and
  on which names are types and templates at that point (the parser's
  `declared_names`), not on analysis.  A parsed unit keyed like HU1's plus
  the names its parse looked up (as HU1 keys macros) can be replayed into
  the tree as HU1 replays tokens.  That is the same record/replay shape, in
  one module (`parse/`), without touching sema.
- Analysis per header needs records whose indices mean the same in every
  TU that composes the unit: either a global index space per build (layers,
  HU3: one central change in the table index types and `owned_array`, but
  in-place writes to a shared entity need an overlay, and lookups in a
  namespace reopened by many units need the scopes of all of them), or
  replaying the analysis' effects with indices translated (a journal per
  container, which needs a schema of which fields are indices of which
  table).
- Both standalone and vbuild: a unit cache is process-wide (HU1's); a
  standalone `vpp` of one TU records and gains nothing, and loses nothing
  measurable (recording is off unless `-fcxx-header-units`).

### The design chosen (2026-11-30): precompiled headers as decision trees

The user's direction: compile a header down the way a precompiled header
is, to a decision tree.  Two parts:

1. **A decision tree per header file** (file identity, options key): each
   node tests one input of the header (a macro's definition and place,
   whether a name is a macro, `__FILE__`, `__INCLUDE_LEVEL__`, later the
   kind of a name for the parser and the declarations a lookup found for
   the analysis); each leaf is one compiled variant.  Variants share the
   tests they have in common (a header's inputs are read in the same order
   until its variants part), so an `#include` evaluates each input once.
   A leaf carries the result at every level that has one: the tokens
   (HU1), the syntax tree (parsed units), the analysis (precompiled
   units).  The tree is HU1's variant list made a trie.
2. **The analysis leaf as an object file**: the header's records (its
   entities, types, declarations) with local indices, and every reference
   outside the header (`std::size_t` from `<cstddef>`, a base class from
   another header) as a relocation: name, kind, signature, resolved
   against the TU's state when the unit is loaded, then the records
   appended with an index offset.  No index space per build, no layers in
   sema: the analysis keeps its per-TU arrays and only loading is new.  A
   later write to a loaded record (a class completed, a member defined) is
   a write to the TU's copy.  The front end's indices are typed
   (`table_index<entity_tag>`, `<type_tag>`, `<token_tag>`), so which field
   points into which table is in the types: the relocation schema can be
   listed per record and checked by the compiler.  What the analysis of the
   header depended on in the TU (the declarations its lookups found
   outside it) becomes inputs of the tree, so a TU that declares an
   overload earlier gets another leaf or the text.

Order: the tree (HU1's cache on it); parsed leaves (parser only: a
header's syntax tree depends on its tokens and on the kinds of the names
it looked up); the inventory of the analysis records (index fields by
type, references out of the header) and one experiment, `<cstddef>`
loaded into TUs and every analysis output compared; then the analysis
leaf.  HU2-HU6 below are the earlier plan, kept for the record.

### Step 1, the decision tree.  Status: done (2026-11-30).
`header-units.h` (`unit_tree_node`, `unit_test_kind`): per (file, options
key) a trie over the variants' tests in the order the inputs were read; an
`#include` walks it testing each input once.  A unit whose next input is not
a node's test waits there and is tested in full (not seen so far).  0 of 46
Stockfish and 0 of 24 V8 token dumps differ; instructions as with the list
(the input checks were not the cost).

### Step 2, parsed leaves.  Status: first version built (2026-11-30).
Measured first: 83% of top-level parsing (17.7G of 21.4G, Stockfish) is in
declarations whose tokens all lie in one header and parse without a
diagnostic.

Built (`src/frontend/cplusplus/parser/parsed-units.{h,cpp}`): a top-level
declaration of a header unit's own text, parsed with the parser at rest at
the global scope, becomes a chunk of that unit (`header_unit::chunks`,
behind the registry's lock): its nodes and child lists relative to its
first node and token, what it added to `pending`, `split_tokens`,
`template_names_as_types`, the tokens it named, and a **call log** of
declared_names: every public method notes its call while a chunk is
recorded (the `_impl` methods are the old bodies; only the outermost call
is noted, they call each other), with scopes as the value number of the
call that gave them, names by spelling, answers, and
`complete_contexts` (a counter the parser sets itself, which lookups read:
without it the replayed lookups of class members ran outside the
complete-class context).  Replay, where the next top-level token starts a
chunk of the unit being replayed: the tokens are made as without it, the
log's calls made again and each answer compared; on a difference the
declarations are rolled back and the declaration parsed.

Verified: Stockfish's `-fcxx-dump=syntax` and `-fcxx-dump=analysis` of all
TUs byte-identical with and without, 2 rounds (0 of 46 each); V8, 16 TUs,
syntax 0 of 16; `cxx-run` 7792/7792, `cxx-sema --check` unchanged.
Stockfish: 24482 chunks replayed (6.2 M tokens), 311 whose names answered
otherwise.  Preprocessing and parsing 39.10G -> 25.37G instructions, of it
about 1.2G from parsing (the rest is HU1): most of the big declarations are
not chunks yet.  Why (Stockfish, tokens of declarations not recorded): a
scope from outside the chunk 3.9 M, `specialization_regions` changed 3.4 M,
kept as tokens 0.7 M, spanning files 0.5 M, `friend_names` 0.1 M.

**Skia (2026-11-30)**, the GN build `work/skia-src/skia/out/vcc`, 551 C++
TUs (`vbuild -t compdb`; `bench/build/header-units.py --hash`: `vpp --batch`
keeps a hash of each output, `VPP_BATCH_HASH`):
- Found by Skia, fixed: the declarations one macro expansion makes
  (`SK_MAKE_BITFIELD_OPS`'s operators) all start at the expansion's place,
  so a chunk was found by its start and replayed onto another declaration
  of the same expansion (109 of 551 syntax trees differed).  A chunk now
  keeps a hash of its tokens (kind, line flags, spelling) and a replay
  compares it first.  `VCC_CHUNK_CHECK=1` (a developer's check): where a
  chunk would be replayed, the declaration is parsed instead and the two
  compared (`=2` prints both logs); it found this.
- Now: 0 of 551 token dumps, 0 of 551 syntax trees, 0 of 551 analysis
  dumps differ; 635,144 chunks replayed (103 M tokens), 11,987 whose names
  answered otherwise.
- What a Skia TU's work is (232 `src/core` TUs, instructions through each
  phase, full TUs against only their `#include` lines): preprocessing
  169.1G / 171.9G, + parsing 349.7G / 354.9G, + analysis 467.6G / 470.0G,
  + code 478.1G / 474.2G.  **The main files' own work is under 1%**: every
  TU spends about 2G processing headers other TUs process too.  Processing
  each header once per build has a ceiling far above 10x.
- Units today (232 TUs through analysis): instructions 469.6G -> 344.0G
  (-27%), CPU single-threaded 48.6 s -> 42.1 s; with 6 threads slower:
  user 55.1 -> 62.1 s, wall 9.9 -> 12.4 s.
- All 551 TUs in one process under an 8 GB cgroup (`systemd-run --user
  --scope -p MemoryMax=8G -p MemorySwapMax=0`), through analysis, `-j 6`:
  without units 34.4 s wall, 168.5 s user, 1.56 GB peak; with units 44.9 s
  wall, 154.7 s user, 3.24 GB peak.  The cache fits; the threads wait on
  the registry's one mutex (every `#include` and every top-level
  declaration takes it).

**Lock-free reads (2026-11-30):** the tree's roots, edges and leaves and
each unit's chunks (64 lists by start offset) are singly linked lists that
grow only at their heads, published by a release store, read with acquire
loads and no lock; writers (publishing a unit or a chunk, allocating a
recording) keep the mutex.  The statistics are per thread.  Skia `src/core`,
232 TUs through analysis, `-j 6`, back to back on a loaded machine: without
units 14.9 / 13.6 s wall, 68 / 70 s user; with 11.8 / 11.2 s, 61 / 60 s:
now 20% faster in wall time (it was 25% slower).  0 of 551 Skia syntax
trees differ; Stockfish twice under TSan with 6 threads: no report.

**Conversion cached, chunks keyed by unit position (2026-11-30):** a
profile of Skia with units showed phase 7 again in every TU (`make_more`,
`lexer::convert`, float literals' `vsoftfloat_parse`: about 17%), malloc
and free 13% (the replay's arrays per declaration), the chunks' spelling
hash 3%.  Now the preprocessor says which unit and position each token came
from (`token_unit`); the token stream takes the unit's cached conversion
(`header_unit::converted`, kept while the unit is recorded, a literal's
value copied into the TU's lexer) and records each token's unit position; a
chunk is keyed by its first and last token's positions in the unit (exact,
no hash); the replay's arrays are the parser's, reused.  Canary
(`bench/skia/canary.sh`: Skia `src/core`, 232 TUs, syntax and analysis 0 of
232 differ): preprocessing+parsing 351.1G -> 220.2G with the conversions,
-> 199.7G with the keys and arrays (1.76x).

### Exploration: what reaches 10x and more on Skia (2026-11-30)

Skia `src/core`, 232 TUs, instructions without units: **478G**:
preprocessing 169G (35%), parsing 181G (38%), analysis 118G (25%), code
about 10G (2%).

| measure | value | what it says |
|---|---|---|
| main files' own work | < 1% | all of it is headers |
| text unique to one TU (tu-overlap, vpp) | 1.6% (+4.4% variants of a header) | **ceiling 16.7x** if each shared header instance costs once |
| shared from the first token (prefix) | 7.1% | snapshots of whole states cannot get there |
| code symbols another object also defines (clang's objects) | 5% | code generation is no lever (2% of the work) |
| today with units, preprocessing+parsing | 351.1G -> 199.7G | 1.76x |

Why today's units stop near 2x: a replay still costs every TU work in
proportion to the size of the headers it includes.  The preprocessor
replays each unit token through `next()` with its identifier translated
by spelling (per-TU identifier numbers), the token stream appends each
token, the parsed chunk re-runs its names log (a hash lookup per call) and
copies its nodes.  That is cheaper than preprocessing and parsing, but not
by 10x.

What 10x needs: the per-TU cost of an included header far below what
processing it costs: **loading, not replaying**.  A header's state
(tokens, tree, the parser's names, then the analysis' records) as arrays
that a TU takes by a copy and an index offset, or refers to without copying:
- **Build-wide identifiers (HU2)** first: with one identifier table shared
  by all TUs (concurrent, insert-mostly: the place for a battle-tested
  concurrent hash map), a unit's tokens and names need no translation per
  token, and its arrays can be copied as they are (memcpy plus a location
  and index offset).  Estimate: a Skia TU has about 500k tokens: 20 MB of
  tokens plus a tree of similar size, a copy of some 10 ms (tens of
  millions of instructions) against about 1.5G instructions to preprocess
  and parse them today: 30x or more cheaper.
- **The parser's names per unit as a delta**: what a header declares, by
  scope path, merged into the TU's `declared_names` in bulk; the names it
  depended on checked once per unit (the decision tree's inputs), not per
  call.
- **The analysis (118G)** the same way: the object-file leaf of the design
  above, loaded by copy and relocation.  Instantiations the TUs share
  (zapcc's lever) are part of it.
- **Lazy, demand-driven use** of a header (a TU analyses only what it
  names) is the step after: it makes the per-TU cost follow use, not size.

**30x needs laziness, not only sharing (the user's target, 2026-11-30).**
Sharing alone is capped at 16.7x on Skia: the unique text and the variants
(6%) are still processed once each, and a copy per TU comes on top.  What a
TU actually needs, measured on `SkPath.cpp` (`-fcxx-dump=lookup-claims`
and `analysis`: the header declarations its own text looks up, closed
over what those declarations look up): **33 of 5,192 top-level header
declarations (0.6%), 5.4% of the header lines** (an upper bound: a namespace
block counts whole when one thing in it is used; a lower bound in method:
only recorded lookups are followed, not members found through `.`, bases,
layouts or end-of-TU instantiations).  A Skia TU includes some 20x more
header text than it uses.  So the design that can reach 30x: each header
preprocessed once per build and split into its top-level declarations
cheaply (bracket matching, the names they declare); a declaration parsed
and analysed only when a TU looks it up, once per build, and shared.
All of `src/core` (`bench/build/header-use.py JOBS AN LC`, 231 TUs with
both dumps):

| header lines | count | |
|---|---|---|
| processed today (every TU its headers) | 11.76 M | |
| distinct over the build (16,014 top-level declarations) | 182 k | **64.6x less: sharing** |
| used by any TU (834 declarations) | 20 k | 585x less: sharing and laziness |

The sharing figure counts declarations once each; tu-overlap's 16.7x was
lower because it counted every differing expansion of a header as work of
its own (a declaration-level cache shares more than a header-level one).
The use figure is not to be relied on: vcc's lookup claims come only from
what its analysis fully analyses, and it refuses or skips much of Skia's
C++ yet (`SkYUVPlanesCache.cpp` shows 6 of 4,968 declarations used, the
median TU 0.1%).  Real use lies above that; **clang measured it**
(`bench/skia/pch-use.py`: per TU a PCH of its `#include` lines, the TU
compiled `-c` against it with `-Xclang -print-stats`, which counts what
clang loaded lazily from the PCH), 210 of the 232 `src/core` TUs:

| from the PCH | read | |
|---|---|---|
| declarations | 5.22 M of 12.23 M | 42.7% (per TU median 41.9%, 26-79%) |
| types | 4.92 M of 12.26 M | 40.2% |
| identifiers | 0.95 M of 3.04 M | 31.2% |
| macros | 4,862 of 735,406 | 0.7% |

So a Skia TU needs about 42% of the declarations it includes (clang counts
members and parameters; a class read reads its members): laziness alone is
worth about 2.4x, not 20x.  What 30x then takes: each declaration processed
once per build (shared: about 1/65 of today's per-TU work, by the line
count above) and each TU loading the 42% it touches.  Per-TU cost against
today about 0.42 x (load / process) + 1/65: 34x if loading costs 1/30 of
processing (memcpy-like: what clang's PCH and modules reach), 17x at 1/10.
**The load path decides it**: today's replay (tokens remade, names logs
re-run) is far from 1/30.

Next experiment, cheap and decisive: load a unit's preprocessed tokens in
bulk (one copy per unit, no `next()` per token) on build-wide identifiers,
and measure the per-TU cost of a header against today's replay and against
preprocessing it.

**The goal set (2026-11-30): Skia 10x, ideally 20-25x, by each header
parsed (and analysed) once for the whole build and shared by every TU,
in-process.**  What stands between today and that:
1. The registry's lock: done (above).
2. Copies per TU: a replay still remakes the tokens (from the
   preprocessor's replay), re-runs the names log and copies the nodes:
   work proportional to the header's size in every TU.  Once per build
   means a TU refers to a shared, immutable parsed header instead: the
   token stream and the tree as segments (the TU's own, and shared ones),
   which the syntax views (`SyntaxContext` holds the two arrays' data
   pointers) and the token stream's indexing then read through.
3. Analysis (117G of the 478G): the same for the analysed declarations
   (object-file-style leaves with relocations, or shared segments with a
   per-TU overlay for what a TU writes into a header's records).

Next: scopes from outside a chunk as relocations by name (the path of
namespace and class names from the global namespace, resolved in the
replaying TU); `specialization_regions` written and read through the log
(the parser keeps a primary template's scope and its specializations'
template-id tokens across declarations: their reads are inputs); kept-as-
tokens declarations' `unparsed_reasons` relocated.

Verify: every TU's `-fcxx-dump=syntax` and `analysis` byte-identical with
and without, in one batch, Stockfish and V8 (bench/build/header-units.py
`--dump`); objects of `vtest suite cxx-run` unchanged.  Measure: parse
instructions against the 18.9G of section "Measurements".

### HU2. Build-wide identifiers and types.  Status: not started.
Identifier numbers and hash-consed types shared by all TUs of a build
(concurrent insert, immutable records), so tokens and types of one unit mean
the same in every TU.  Verify: objects byte-identical; TSan.

### HU3. Layered storage.  Status: not started; the large step.
`owned_array` gains a base layer (immutable, shared) and an overlay (per TU)
with one index space (section 3); entities' in-place writes go to the
overlay through accessors.  Done container by container, each commit
keeping objects byte-identical, with an assertion build that traps a write
to a frozen layer.  Order: tokens and tree, names, types, entities, the
analysis' arrays, instantiations.

### HU4. Units analysed alone and composed.  Status: not started.
A unit is parsed and analysed in a context of its nested units, frozen, and
composed into a TU at its `#include`: its exported macros enter the TU's
table, its names the TU's lookup structures (by reference to the unit's
scopes, not by copy).  Pending work drained per TU on demand.  Verify: the
C++ suites and Stockfish with every eligible include composed: symbols and
sizes equal to textual inclusion (order may differ, as for the prefix:
PLAN-cxx-snapshot 3.2 #4), `bench` node count, json's tests.

### HU5. The lookup check.  Status: not started.
Each unit records the namespace-scope names and specializations its
analysis depended on; composing checks them against the TU's visible
declarations and falls back on a conflict.  Verify: `src/test/cxx/units/`
with one TU per way a unit can mean something else (an overload declared
before the include, a specialization, a using-directive, a macro that
changes a nested include) where the result must equal textual inclusion;
the suites and three projects with no unexpected fallback.

### HU6. Shared instantiations.  Status: not started.
Specializations whose template and arguments come from units only are
instantiated once per build and shared (immutable once complete); TUs ask
the cache before instantiating.  Verify: as HU4; measure the share of a TU's
instantiation work it removes.

### HU7. In vbuild.  Status: not started.
Units live in vbuild's process, shared by its in-process compile threads
(PLAN-build B3); the scheduler orders TUs so units are built once and used
while hot, and evicts by remaining reuse within the memory budget
(PLAN-build "Store and memory").  Later: frozen units written to `.vbuild/`
for reuse across runs (the arrays are position-independent; PLAN-cxx-snapshot
4.6).  Verify: PLAN-build's gate (cold build time vs ninja + clang, peak
memory) on Stockfish, then Skia and V8.

## 5b. Simpler routes measured (2026-11-30)

Skia src/core, 232 TUs, `-H` include trees (header bytes as the measure):

- Parsed chunks with specialization and outside-scope relocation: 72.3 M
  tokens of declarations replayed (42.9 M before), 0 of 232 dumps differ,
  but preprocessing+parsing 306.9 G against 199.7 G before and 351.1 G
  without units: 175 k replays answered otherwise and were reparsed, and
  `semantic_analysis::spelled_once` is 32 % of the run with units.  The
  per-declaration check costs more than it saves.
- Shared include prefixes (the prefix snapshot of vccd): 13.1 % of the
  1038 MB of header bytes lie in a prefix another TU shares, because each
  TU includes its own header first.  At most ~1.15x: dropped.
- Distinct header bytes are 13.0 MB: a ceiling of 79.9x.
- libc++ and system headers are 88.8 % of the header bytes: 1123 distinct
  headers; 128 distinct sets over the 232 TUs, median 781 headers a TU,
  each a subset of the 1123.

The route this points to: one image of the whole standard library per
macro variant (what `import std` is in C++23, and clang's std module),
analysed once, mapped and loaded lazily by every TU; then the same for the
project's own include directories.  Per-TU cost in the model:
0.112 own headers + 0.888/30 + main ~0.01 = 0.15 (6.6x) with the std
image only; with the project headers imaged as well about 1/30 + 0.01 =
0.043 (23x), more with lazy loading (TUs use ~42 % of what they include).
What it needs to hold: a header's meaning does not depend on declarations
before it beyond its own includes (true for libc++ by design; to be checked
for the project's headers), and declarations a TU did not include must not
change its overload resolution (the std module's accepted relaxation).

### The standard-library prelude (2026-11-30)

A prelude header of the 48 system headers src/core includes directly
(libc++, clang's intrinsics, a few glibc ones), force-included first in
each of the 232 TUs (`-include`), vpp -fsyntax-only in one batch:

- Meaning: no TU changes.  The same 232 pass, with or without it (76
  failed before PR #859, a delegating-constructor bug, all with the same
  first error either way).
- Cost before PR #860 (spelled_once rescanned every token per call,
  quadratic, 20 % of a TU): 681.9 G plain, 1961.1 G with the prelude.
- After: 475.7 G plain (2.05 G a TU), 1165.5 G with the prelude (5.02 G a
  TU), 4.68 G for the prelude alone: 0.34 G a TU after it.
- A snapshot after the prelude that costs nothing to start from (fork,
  copy-on-write) would make the 232 TUs 4.68 + 232 x 0.34 = 84 G: 5.7x on
  475.7 G, 8.1x on the 681.9 G before the fix.  The rest is the project's
  own headers and the main files: the same image for Skia's include
  directories is the next factor.

### Skia's own headers in the prelude (2026-11-30)

The prelude extended with the project headers that two or more src/core
TUs include (355 of 444; the 89 used by one TU stay with it), in order of
first appearance: 397 headers.

- One needed its includer's context: `src/opts/SkOpts_SetTarget.h`
  (requires `SK_OPTS_TARGET`).  The `src/opts/*_opts.h` headers are
  compiled once per CPU variant under the includer's `SK_OPTS_NS`: with
  them in a fixed prelude, the 8 `*_opts*.cpp` TUs fail.  Left out, all 232
  pass.  An on-demand image keys such a header by the macros it reads
  (the HU1 decision tree), so it needs no list.
- 475.7 G plain; 1641.9 G with the prelude (7.077 G a TU); the prelude
  alone 7.034 G: 0.043 G a TU after it.
- With a free snapshot after the prelude: 7.03 + 232 x 0.043 = 17 G,
  about 28x on 475.7 G (40x on the 681.9 G before PR #860).

Not shown yet: that the TUs mean the same with the prelude (only that
they pass); the cost of starting from a snapshot (copy-on-write faults,
or the image's loading); code generation, outside -fsyntax-only.  The
image should grow on demand: a header analysed by the first TU that
includes it under its macro inputs, kept if its meaning depends only on
its own includes and those macros.

### The fork after the prelude, measured (2026-11-30)

`vpp --cxx-prefix-batch` (doc/PLAN-cxx-snapshot.md CS4) with the 397-header
prelude as `-fcxx-prefix=`, the 232 src/core TUs, -fsyntax-only; all 232
pass.  Instructions (load-independent):

| | instructions |
|---|---|
| one batch process, each TU its own includes | 475.7 G |
| forked after the prelude | 57.6 G (8.3x) |
| + a child frees nothing (`free` a no-op in a forked child) | 47.0 G (10.1x) |
| + emitted_functions_needed over a candidate list | 39.5 G (12.0x) |

- A child's teardown freed its whole heap: 59 % of its page faults (each
  malloc chunk header written, so each inherited heap page copied) and a
  fifth of its instructions.  A forked child should exit without
  destructors once its outputs are written.
- `emitted_functions_needed` scanned the whole entity table on each of
  about 11 rounds of `instantiate_pending`: ~270 k entities, 258 k of them
  the prefix's, of which ~7.8 k can still change (functions not yet
  needed, static data members of classes, virtual destructors).  The
  prototype keeps those in a list (`VCC_EFN_CANDIDATES=1`); it is not
  sound yet: an entity whose kind or flags change after it was looked at
  is missed, so the fields' setters must mark it.  cxx-run passes with it.
  It helps any large translation unit, not only a prefix.
- CPU and wall (6 at a time, load average 18, so rough): 66.7 s CPU and
  11.4 s wall for the batch, 17.9 s and 4.1 s forked: 3.7x and 2.8x.
  System time is 7.6 s of the forked 17.9 s: copy-on-write faults from new
  allocations and from writes into the prefix's tables (`entities::bind`).
- What is left per TU is 0.14 G against the 0.043 G of the -include
  difference: the repeated end-of-TU work and the copied pages.  The
  levers: no writes into the prefix's pages (an immutable base with a
  per-TU overlay, PLAN-cxx-snapshot 4.5, or threads over one image instead
  of fork), and end-of-TU work proportional to the TU, not to the prefix.

### Where the forked children's time went (2026-11-30)

Children with an empty main file cost almost what the real TUs cost
(11.4 s wall against 12.6 s, 1.57 M faults against 1.88 M): the time was
per child, not per file.  A thread-time split of a child: 25 ms in
`end_translation_unit`, nothing elsewhere.  `instantiable_early` let the
prefix instantiate only system headers' templates, so every child
instantiated the project's again at its end, writing into the prefix's
pages (~6.8 k page copies a child).

- `VCC_PREFIX_EARLY=1` (prototype) lets the prefix instantiate the
  project's templates too.  [temp.point]/7 allows it: different meanings
  at two points of instantiation are ill-formed, no diagnostic required,
  and [temp.expl.spec]/7 wants an explicit specialization declared before
  the first use.  Still to do: notice a TU that specializes what the
  prefix instantiated, and compile it the normal way.
- src/core, 232 TUs, all pass: 39.5 G -> 19.6 G instructions (24x on the
  475.7 G batch), 1.88 M -> 0.62 M faults; empty children 31.9 G -> 9.1 G,
  1.57 M -> 0.145 M faults; one at a time 15.7 s -> 7.4 s wall (loaded
  machine).
- The rest of the system time: fork + exit costs ~14 us per MB of the
  parent's resident memory (a 232-fork test: 0.39 ms at 30 MB, 4.2 ms at
  300 MB, 12 ms at 1 GB; huge pages 1.9 ms at 300 MB, no gain at 1 GB).
  The parent is 310 MB resident: ~1 s of the 2.3 s of system time of the
  empty children.  Transparent huge pages are not involved (madvise only,
  no splits).
- So per-TU processes pay for the prefix's size every time.  The levers:
  a smaller prefix image (310 MB for 397 headers), or no process per TU:
  threads over one immutable image with a per-TU overlay
  (PLAN-cxx-snapshot 4.5), which copies no page tables and no pages.

### What a forked child writes of the prefix (2026-11-30)

The case for threads over one image instead of a process per TU (the fork
costs ~14 us per MB of the parent: ~4 ms here).  Measured with soft-dirty
bits (the parent notes its resident pages per mapping, a child clears the
bits after the fork and counts at exit), 20 of the src/core TUs, with
`VCC_PREFIX_EARLY` and the candidate list:

| mapping | resident | a child writes | share |
|---|---|---|---|
| malloc's main heap | 82.7 MB | 2.99 MB (0.57-7.88) | 3.6 % |
| an 8 MB mapping (the job thread's malloc arena, likely) | 8.0 MB | 1.93 MB | 24 % |
| entities | 31.7 MB | 0.18 MB (max 0.91) | 0.6 % |
| entity details | 17.4 MB | 0.13 MB (max 0.60) | 0.7 % |
| tokens, syntax nodes, semantic nodes, types | ~80 MB | < 0.1 MB | ~0 |
| all | 294 MB | 6.0 MB | 2.0 % |

- Five sixths of the writes are malloc's: new allocations in the
  inherited heap's free space and growth of arrays held there.  A thread
  with its own allocations writes none of it.
- The writes into the prefix's own records are ~80 pages of entities and
  details per TU: a few hundred records.  Tokens and the trees are not
  written.
- So PLAN-cxx-snapshot 4.5's immutable base need not be a rewrite of the
  data model: a read-only base, per-thread allocation, and an overlay for
  the few tables a TU writes into (entities, details, and what the heap's
  writes are: likely hash slots and name scopes, to be attributed by
  array next).

### The heap writes, by array (2026-11-30)

vpp's malloc, calloc, realloc and free recorded each live block of the
parent with its allocating caller (frame pointers give one frame: the
inlined `owned_array` growth names its user); each child mapped its
dirty inherited pages to the block covering them.  Per child, 20 TUs:

| what | written | |
|---|---|---|
| `entities::grow`'s 8 MB block | 1978 KB | entities' hash slots: `bind` inserts at random |
| malloc's free space (no parent block) | 1490 KB | allocations reusing the parent's freed memory |
| `record_chains::ends_of` | 492 KB | lazy chains brought up to date by readers (2.2) |
| `types::grow`'s block | 401 KB | the type table's hash slots (`intern`) |
| entity records (their arena) | 181 KB | entities written in place |
| entity details (their arena) | 132 KB | details written in place |
| `emitted_functions_needed` | 125 KB | the candidate list (the TU's own state) |
| `semantic_analysis::used` | 112 KB | the set of used entities |
| `preprocessor::identifier_lookup` | 72 KB | identifier hash slots |
| `find_instantiation`, `instantiations_of_templates` | 69 KB | the instantiation index |
| `grow_argument_scopes` | 57 KB | argument scopes |
| `declared_names::by_name`, `enter`, `declare_in_impl` | 74 KB | name scopes |

What a thread over one image needs, by kind:
- Per-thread allocation: the free-space writes and the TU's own arrays
  (candidates, `used`, argument scopes) are the TU's and go away.
- Hash tables with inserts (entities' slots, types' slots, identifier
  slots, `by_name`, the instantiation index): a frozen base table and a
  small per-TU table searched second; the base never takes an insert.
- Lazy caches written by readers (`record_chains`): brought up to date
  before the freeze, so a reader writes nothing.
- Records written in place (entities, details): a per-TU copy of the
  record on its first write, found through a per-TU bitmap (a bit per
  base record) or a small map; a few hundred records per TU.

### Frozen bindings, and what is left of the fork (2026-11-30)

`entities::freeze_bindings` (with `VCC_PREFIX_FREEZE=1` at the prefix's
boundary): the slots become a base that takes no more writes, the
translation unit's bindings go to a table of its own searched first (the
base takes the slots' block itself).  The first overlay of the thread
design, tried in the fork model; all 232 pass.

- Faults 618 k -> 513 k (the ~2 MB a child wrote into the slots), 19.7 G ->
  19.8 G instructions (a lookup searches two tables), time unchanged
  (system 1.77 -> 1.70 s one at a time): faults are cheap now, the rest of
  the system time is fork and exit.
- Same load, src/core 232 TUs, -fsyntax-only: the batch 48.9 s wall one at
  a time, 11.41 s wall and 64.8 s CPU six at a time; forked after the
  prelude 4.65 s one at a time (10.5x), 2.87 s wall and 9.85 s CPU six at a
  time (4.0x, 6.6x), of it 4.5 s system: forks and exits of one parent
  contend.
- So the overlays pay only together with threads: the fork's cost goes
  only when no process is made per TU.  Before threads run concurrently,
  every write a TU makes into shared state needs its overlay, including
  the preprocessor's (identifier table, macros, files), not only the
  analysis' (the table above).

### The forked prefix with -c, and the 10x question (2026-11-30)

Skia src/core, 232 TUs, -O3, objects (not linked or run), the 397-header
prelude.  clang++ 15.5 s wall at 6 jobs, 758 G.  vcc's code is about 3.5x
the size of clang's (5.07 MB against 1.46 MB of text): an earlier "same
size" was a measurement of clang's objects written over vcc's.

| | instructions | wall -j6 | wall -j16 |
|---|---|---|---|
| batch (and vbuild) | 505 G | 7.37 s | 5.26 s |
| forked, `VCC_PREFIX_EARLY`, `VCC_EFN_CANDIDATES` | 115 G | 4.42 s | 3.27 s |
| + `VCC_LOWER_LAZY=2`: no symbols up front for the prefix's declarations; the quadratic `outer_parameter_clashes` cached | 82.9 G | 3.65 s | 2.82 s |

- All 232 compile.  Against the batch's objects: 218 define the same
  symbols; 4 lambda `__invoke` functions missing (a link could fail), 31
  inline functions more, 21 symbols of another size.
- cxx-run 7852 pass (the lazy rule is off without its variable).
- The prefix alone is 0.55 s, serial.
- 10x in wall: 1.5 s against clang's 15.5 (0.74 s against vcc's 7.37 at
  6 jobs); now 4.2x and 2.0x at 6 jobs.  6.1x in vcc instructions.
- What is left per file: the lowering walks the prefix's declared names
  and definitions in every child; bodies the file emits; mangling of
  local classes; system time 6.3 s (fork of 310 MB, page faults).

**Prefix functions lowered only when used** (`VCC_LOWER_LAZY=3`).  A child
with an empty main file lowered every inline function of the prefix and
the back end dropped them all (213 M instructions a child, ~49 G of the
82.9 G): lowering's waiting list skipped functions marked needed, which
the prefix's early instantiation had marked.  A droppable function whose
definition is in the prefix now waits for a use.

| | instructions | wall -j6 | wall -j16 |
|---|---|---|---|
| batch | 505 G | 7.40 s | 5.33 s |
| forked, `VCC_LOWER_LAZY=3` | 50.9 G | 2.43 s | 2.16 s |

228 of 232 objects define the batch's symbols; 5 unreferenced local
functions missing, 4 extra, 10 sizes differ.  Over all 232: the same
4 783 global definitions and the same 237 unresolved references.  Not
linked or run.  Against clang's 15.5 s at 6 jobs: 6.4x (with vcc's code
3.5x clang's size).

**Huge pages for the forking parent** (`VPP_HUGE=1`): the parent's writable
anonymous memory collapsed (`MADV_COLLAPSE`) before the forks, and the
prefix lazy level read once (a `getenv` per prefix declaration was 2.7 %
of a child).  Forked `-c`, -j6: 46.6 G, 2.16-2.20 s wall, system 4.3 ->
3.0 s (2.14 s, 2.7 s with `glibc.malloc.hugetlb=1` too).  228 of 232
objects define the batch's symbols, as before.

User-space CPU samples by kind (batch / forked): malloc 8.7 / 2.0 %,
lexing and token conversion 12.5 / 1.4 %, float literal conversion 2.6 /
0.1 %, functions named for hashing and lookup tables 6.2 / 3.3 % (a lower
bound: inlined hashing counts in its caller), I/O functions 0.2 / 0.2 %.
System time: batch 2.5 of 43 s, forked 3.0 of 9.8 s.

## 6. Risks

- **HU3 touches every part of the analysis**, which others change daily (the
  C++ front end is under active development by several sessions).  Each
  container's move must be a small commit with byte-identical objects, and
  coordinated.
- **Context sensitivity of C++ is wider than lookup:** two-phase lookup at
  instantiation, ADL into namespaces the TU added to, `#pragma` state,
  `[[deprecated]]`-style diagnostics that depend on what came before.  HU5's
  list is a start; real projects decide.
- **Memory:** every unit of a build resident at once may exceed the budget
  at V8 scale; eviction then costs a rebuild of the unit.
- **Diagnostics** a header emits are emitted once per unit, not per TU: the
  TU must replay them so that a build's messages are the same as today's.
- **Debug information** refers to the unit's declarations: per TU emission
  must be unchanged (`-g` objects compared).

## 7. Decisions for the user

- **D1. Order:** HU1 (preprocessing only) first, as a step that pays alone
  and proves build-wide sharing in vbuild's threads, or HU3 (layered
  storage) first, as the step everything after depends on?  Recommendation:
  HU0 and HU1 first; HU1 is small and its numbers say how much the later
  steps must deliver.
- **D2. Granularity:** a unit per header file (this plan; no merging), or per
  top-level include closure (fewer units, but duplicate declarations across
  units to merge)?  Recommendation: per file.
- **D3. What "verified" means:** objects byte-identical to textual inclusion
  where the order of declarations is unchanged (HU1, HU2, HU3), symbols and
  sizes equal plus the projects' own tests where composing changes the order
  (HU4 on).  As PLAN-cxx-snapshot D5.
- **D4. Coordination:** HU3 changes the front end's data model while other
  sessions work in it.  Who owns the C++ front end's storage during HU3?

## 8. Prior art

clang: precompiled headers, header units and `-fmodules` with local
submodule visibility (per-header visibility without merging), the
redeclaration merging of `ASTReader`; zapcc (a clang server caching
template instantiations across TUs); GCC's header units for C++20 modules;
Microsoft's header units (`/headerUnit`); `doc/RESEARCH-compile-server.md`
and `doc/RESEARCH-cplusplus.md` in this repository; PLAN-cxx-snapshot (the
prefix fork, whose CS2 stop and CS5 validation carry over).
