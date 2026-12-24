# The standard's examples as a conformance suite

Status (2026-12-24): the suite runs for C++20 (n4861) in CI, `vtest cxx-spec`.  Of 1,086 recorded verdict lines
(`src/test/cxx/spec/n4861/results.tsv`) 17 are refused and 8 wrong: inheriting constructors (2), `[basic.namespace]`,
`[format.formatter.spec]` and module interfaces (4).  Fragments, the other editions and other compilers are open.

The suite is generated, never annotated by hand, and scores the whole analysis against the standard's own verdicts;
clang's tests encode clang's behaviour, bugs included.

## Which standards

`src/scripts/cxx-spec.py --tag` clones any tag of github.com/cplusplus/draft and
knows the names of n4861 (C++20), n4950 (C++23) and n4659 (C++17).  The LaTeX
sources are on GitHub from C++14's drafts on (n4140 is C++14; C++11's n3337
predates the repository's LaTeX layout and needs checking in SE2).  Order:
C++20 (the front end's target), then C++23 (n4950), then C++17 (n4659) and
C++14 (n4140); C++11 only if its tag converts.  "The whole standard" is the
newest draft with the older ones as `-std=` variants of the same examples.

Side by side: `work/spec/cxx-spec/` stays C++20 (it is what the front end
cites); other drafts go to `work/spec/cxx-spec-n4950/` etc., so links and
citations of C++20 do not move.  Stable names are mostly stable across
drafts but not entirely (C++23 split and renamed some, e.g. `[basic.lookup]`
was rewritten by P1787); the generator keys an example by
(stable name, example number, hash of its code), and a manifest per draft
says which examples are identical in another draft.  An example identical in
two drafts is one test run under both `-std=`; one that changed is two
tests.  Examples removed in a later draft keep their older verdict under the
older `-std=` only.

## Extraction (SE1)

`src/tools/gen-spec-examples.py DRAFT_DIR OUT_DIR [--check]` reads the
generated Markdown (not the LaTeX: `cxx-spec.py` already resolved it) and
writes one file per example, never edited by hand:

- `// spec-example: [dcl.enum] Example 3, n4861 dcl.enum/10` header, the
  `-std=` it belongs to, then the code, its blocks in order with the prose
  between them as comments.
- Each verdict line gets an expectation as a trailing marker the harness
  reads, from the comment: `OK`/`well-formed` -> `accept`; `error`/
  `ill-formed` -> `reject`; `ill-formed, no diagnostic required` -> `ifndr`
  (not scored); `undefined behavior` -> `ub` (not scored at compile time);
  `#1`, `calls f(int)` and similar -> `note` (kept, scored only once a
  hand-written overlay (below) gives it a check, e.g. a `static_assert`).
  Lines without a comment are `accept` when the example has no error
  anywhere in prose.
- Wrapping, by rule, in order: (1) as written; (2) statements at namespace
  scope go into `void spec_example_body() { ... }`; (3) prepend the earlier
  examples of the same subclause; (4) the library examples get
  `#include <bits/...>` from `[headers]` for the names they use.  The first
  rule under which clang's errors match the marked lines is chosen, and the
  rule is recorded in the file.  Clang only chooses the wrapping, never the
  verdict.
- `// ...` elisions become nothing; `...` as an expression stays a
  fragment.
- What none of the rules makes self-contained goes to
  `src/test/cxx/spec/n4861/UNEXTRACTED.md` with the reason (needs a name
  only the prose defines, needs a second TU, needs a module partition, ...),
  not guessed.  Module examples with several TUs (`module` has 11 multi-block
  examples) become one file per TU when the blocks name their files.
- An overlay `src/test/cxx/spec/overlay.txt` (hand-written, small) can fix
  a verdict the regex misreads or add a check for a value stated in prose
  (`f` is 3 -> `static_assert(f == 3)`).  The overlay is the only
  hand-written input; each entry cites the paragraph.
- Completions (SE2b): a fragment whose intent is in the prose (a type `X`
  described only in words, a `// ...` that matters, a value stated but not
  checked) gets a hand-written prefix and/or suffix in
  `src/test/cxx/spec/completions/<stable.name>.<N>.cpp`, never in the
  generated file.  Each completion cites the paragraph it takes the missing
  piece from, is keyed by the hash of the example's code (a changed example
  in a later draft is flagged for review, not reused), and only adds
  declarations or checks: the example's own lines and verdicts are untouched,
  so the score stays the standard's.  The report counts completed examples
  apart, so the hand-written share is visible.

## Location (SE0)

The standard's text may not be redistributed (main moved `docs/cxx-spec/`
to `work/spec/cxx-spec`, made by `src/scripts/fetch-testsuites.sh spec`, for that
reason), and the examples are its text.  So the tests are rendered outside
the tree and only what is ours is checked in:

- `src/tools/gen-spec-examples.py`: picks each example's wrapping with clang
  and writes `src/test/cxx/spec/<draft>/manifest.tsv` (test, rule, line of
  the example, expected verdict per line) and `UNEXTRACTED.md` (reason per
  example, no standard text); `--render` writes the tests from the manifest
  without clang into `work/spec/conformance-examples/<draft>/<clause>/
  <stable.name>.<N>.cpp` (`fetch-testsuites.sh spec` and CI do);
  `--check` (needs clang, ~45 s) says whether the manifest is current;
- `src/test/cxx/spec/overlay.tsv` and, later, `completions/`: hand-written
  corrections and completions (SE2b), our text only;
- `vtest cxx-spec` (harness), its baseline
  `src/test/cxx/spec/<draft>/results.tsv`.

The manifest keeps the suite reviewable in diffs (a rule or verdict that
changes shows there) without the text.  Hand audits like
`doc/audit/dcl.enum/` stay where they are.

## Harness and the number (SE3)

Its own script, `vtest cxx-spec`.  As built it reads vcc's
error lines (`v++ -x c++ -std=c++NN -fsyntax-only`, libc++ headers), not
cxx-sema's `-fcxx-dump=analysis`: the verdict is per line, and an error's
line is what the standard's comment is on.  vcc may stop at a function's
first error, so each error line is compiled in a variant of its own with the
other error lines blanked (line numbers kept; a line that opens or closes a
bracket is not blanked), and the accept lines in one variant with every
error line blanked.  Moving to the analysis dump (per declaration, and the
refusal's subclause) is a later refinement if line verdicts turn out too
coarse.  A refusal is an error saying "the rules of [X] are not implemented
yet" or "does not handle ... yet".

Per verdict line the outcome is:

| outcome | standard | vcc |
|---|---|---|
| pass | accept | accepts |
| pass | reject | an error on that line (or the declaration containing it) |
| refused | either | an error "the rules of [X] are not implemented yet" |
| wrong | accept | an error that is not a refusal |
| wrong | reject | accepts |
| collateral | accept | not reached / error elsewhere made the line unscored |

The number is `pass / scored lines`, by clause, by draft and overall, with
refused and wrong reported next to it: a refused line is missing work, a
wrong line is a bug (each gets a fix or an xfail with its TODO.md item, as
elsewhere).  An example scores 1 only when every line passes; both counts are
reported ("lines 71 %, examples 63 %").  `ifndr`, `ub` and unwrapped
examples are listed, not scored.  The headline is the C++20 language
clauses (not `lib`); `lib` and other drafts are separate rows.

CI: `--check` against `results.tsv` (no pass lost, no failing line passing),
in `src/ci-tests.cmake` (generic job, ~3 s at -j 8; `.github/ci/setup-debian.sh` installs
libc++).  The generator's `--check` needs clang on every example (~45 s, 5
CPU minutes) and is run by hand when the generator or `work/spec/cxx-spec/`
changes, not in CI.  A pass gained updates the
baseline in the same commit (`--bless`).

## Open steps

### SE2b: completions for fragments
A completion (see Extraction) for each fragment the wrapping rules leave
unextracted, `dcl`, `class` and `temp` first.  Verified: each completion
cites its paragraph; with the completion, clang's errors fall on the marked
lines or the difference is explained; the report shows "N completed, M
unextracted with reason".  Status: not started.

### SE5: C++23
`src/scripts/cxx-spec.py --tag n4950 --out work/spec/cxx-spec-n4950`, then the
generator; identical examples shared via the manifest.  Verified: C++23's
number reported beside C++20's; examples new in C++23 listed.  Status: not
started.

### SE6: other compilers
`--compilers`; disagreements reviewed; `doc/UPSTREAM-BUGS.md` entries for
real bugs.  Verified: the three `[dcl.enum]` disagreements of the pilot
reproduce.  Status: not started.

### SE7: C++17 and C++14
n4659, n4140 (and n3337 if it converts).  Verified: per-draft numbers;
examples removed or changed between drafts tested under the right `-std=`.
Status: not started.
