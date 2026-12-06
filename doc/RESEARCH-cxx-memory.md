# The C++ front end's memory

Peak RSS of `vpp -x c++ -fsyntax-only` against `clang++ -fsyntax-only` on
OpenTTD (the CMake precompiled header as `-include`), 2026-11-28, x86-64
Linux, clang 23.  Times are from one run on a shared machine and vary by
tens of percent; the RSS figures repeat to a few MB.

| file | before | after | clang++ | after / clang |
|---|---|---|---|---|
| network/network_command.cpp | 2119 MB | 529 MB | 962 MB | 0.55 |
| openttd.cpp | 973 MB | 370 MB | 429 MB | 0.86 |
| window.cpp | 504 MB | 231 MB | 281 MB | 0.82 |

The objects `vpp -c` writes for the three are byte for byte the same before
and after.  All three are below clang: the largest file by 45 %, the others by 14-18 %.

## Where it went (network_command.cpp, before)

3 674 615 entities of 456 bytes are 1.6 GB of the 2.1 GB.  The 377 625
types (40 bytes each) are 15 MB.  By kind: typedef-names 1.52 M, block
scopes 1.04 M, enumerators 0.41 M, packs 0.22 M, variables 0.12 M,
functions 0.09 M.  Most were template-parameter bindings: a scope and an
entity per template-argument, made on every substitution.  The largest
sites were the constraint check (413 k scopes, also for templates with no
constraint), alias template specializations (246 k) and default
template-arguments (125 k).

## What was done

| change | network_command.cpp |
|---|---|
| no scope for an unconstrained template's constraint check | 2120 -> 1483 MB |
| one scope per (parameters, arguments, enclosing): `argument_scope` | 1483 -> 1040 MB |
| the entity's bools as bit-fields (456 -> 384 bytes) | 1040 -> 941 MB |

Afterwards there are about 1.44 M entities.

## Splitting the entity

A dump of every record after the changes above (network_command.cpp):
1 437 333 records, 1 164 092 of them distinct, and 366 621 distinct once the
name, type, value, enclosing scope and declaration chain are left out, so
interning whole records gains little (and records are mutable, their index
their identity).  A record had 16.7 bytes of non-zero members on average of
384; 75 members, 276 bytes, were set in under 2 % of the records.

So `entity` (120 bytes) keeps what many records set, and `entity_details`
(296 bytes) the rest, made on the first write (`e.edit().x`) and read as the
defaults until then (`e.details().x`).  Copies of an entity share the details
until either writes.  network_command.cpp 941 -> 648 MB, openttd.cpp 583 ->
464 MB, window.cpp 345 -> 289 MB.  cxx-fe-bench: +0.28 % instructions against
main for all the changes here.

## Padding and empty chains

- `entity`'s and `entity_details`' members ordered by alignment: 120 -> 104
  and 296 -> 272 bytes.
- `record_chains` keeps its chains' ends in pages made for keys that have
  records.  Five of them are keyed by entity and had 8 bytes (one 4) for
  every entity, about 40 MB in network_command.cpp.  This also took
  cxx-fe-bench from +0.28 % to -6.6 % instructions against main.

## Attributing every resident page

An `LD_PRELOAD` interposer recording `malloc` and `mmap` call sites, with
`mincore` for large blocks, run under gdb to the end of the analysis, found:

- each token stored twice (`token::preprocessing` and again in
  `token_stream`), about 35 MB in openttd.cpp: only pieces that differ are
  kept now;
- most writes of a detail member wrote the value it had, a default, which
  allocated the 272 bytes, or copied them after a snapshot of the entity
  (`const entity x = ...`) had shared them: `entity::set` writes only a
  changed value, about 20 MB.

## What is left

openttd.cpp, 370 MB resident, after these: the entity table (records,
details, declarations) 101 MB, tokens about 61 MB, the semantic tree 38 MB,
the name binding slots 17 MB, the syntax tree about 23 MB, source files and
the texts the preprocessor makes about 30 MB, instantiation records 10 MB,
then many tables under 10 MB.  Candidates, none measured: a smaller
`token` (40 bytes) and `semantic_node` (48), `binding` (16 bytes a slot),
details per kind, and freeing the syntax of what analysis is done with.

## Freeing the syntax tree (2026-12-06, a reading, nothing changed)

Question: clang's PCH holds no syntax tree; can vcc free the tree of what
analysis is done with (14 MB of a LLVMSupport image, 23 MB on openttd)?

What reads the tree after a declaration is analysed:

- **Records hold views.**  `syntax.h`: a view is a node index read through the
  thread's `SyntaxContext`; `sema.h` has ~665 fields, parameters and members of
  that kind.  Entities keep their declaration's node (redeclaration checks,
  `unsupported`'s `held=`, diagnostics, `-fcxx-dump=bindings` for vref), and
  the semantic tree and name binding slots point at tokens of it.
- **Templates** are analysed again at every instantiation from their syntax
  (`analyse_declarations`, member declarators, default arguments, deduction's
  `closure_reuse` is even keyed by node index): the whole subtree of every
  template, member template and member of a class template stays live.
- **Postponed bodies** (`postponed_bodies`, `analyse_postponed_body`) and
  inline member functions of non-template classes read their body's subtree
  when the class completes, and again for each reanalysis of a member
  declarator.
- **Dumps** (`syntax`, `analysis`, `declarator-claims`, `tree-check.h`) read
  everything.

So no node can be dropped by a rule of the form "this declaration is
analysed": which nodes are still reachable is what the 665 holders say, and
nothing records it.  `tree.truncate()` only serves tentative parses (it takes
back the last nodes; the tree is append-only otherwise, a child's index is
below its parent's), so an in-place free would need a mark-and-compact pass
that rewrites every holder's index.

Measured: libc++ `<vector> <map> <string>` TU, `-fcxx-dump=parser-stats`:
158 105 nodes, 24 bytes each (`syntax_node`: kind 2 + pad, `first_child`,
`child_count`, `first_token`, `end_token`) = 3.8 MB, plus the child lists
(4 bytes a child).  No LLVMSupport or openttd tree in this checkout (`work/`
is absent), so the 14 MB and 23 MB figures above are not re-measured.

Proposal, not done (each needs the measurement on LLVMSupport and openttd
and `cxx-fe-bench.py`'s budget):

1. **Smaller nodes**, no semantics change: `first_child` and `end_token` are
   derivable for most kinds (a leaf-heavy tree: the children of a node are
   appended just before it, so `first_child` is `parent's first_child -
   child_count` summed...).  Cheapest: `child_count` in 16 bits with an
   overflow side table for the rare long `*-seq`, kind in 8 bits where the
   enum allows: 24 -> 20 bytes (-17 %), about 2 MB of the 14.
2. **Free nodes no holder can reach**: only the expression and statement
   subtrees of *non-template* function bodies already analysed and whose
   entity holds no view past `analyse_postponed_body`.  Bodies are the bulk
   of a header's nodes (declarators are the rest).  Needs a "body done" point
   per function and a compaction that renumbers (or a free list: node indices
   stay stable, the freed `nodes` slots are reused, children first).  The
   index stability of a free list avoids rewriting the 665 holders.
3. A prefix image (P3) can drop what step 2 frees, since the image is made
   after the prefix's analysis, with only the nodes the entities hold left.
