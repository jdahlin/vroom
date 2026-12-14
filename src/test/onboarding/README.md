# Beginner C diagnostic repair tests

One directory per mistake, 25 in all: the practical teaching targets, not a measured frequency
ranking.  The learner research is in [compiler-onboarding.md](../../../../doc/compiler-onboarding.md).

## Files of a case

- `broken.c`, `fixed.c` (the minimal repair), `valid.c` (an intentional, valid use of a similar
  construct).  Broken programs are never run.
- `stderr.expect` and `narrated.expect`: the exact default and `-fdiagnostics-style=narrated`
  output for `broken.c`; `stderr.TARGET.expect` overrides the common file for one target.  An empty
  file means the compiler is currently silent (that satisfies nothing).
- `case.txt`: `id`, `title`, `phase` (`syntax`, or `link` for the link story), `flag FLAG` (warning
  flags), `expect LINE SEVERITY PATTERN` (the semantic contract: a diagnostic of that severity at
  that line whose message, label and help match the pattern, case-insensitively, lower-case
  patterns) and `known-gap TARGET REASON` (a documented gap, per target).
- `link-error.txt` (link story only): the text vlink's link error holds.

## Run

```sh
build/linux/src/vtest suite onboarding
build/linux/src/vtest suite onboarding -k B01 --bless    # rewrites the message snapshots; review the diff
```

Exact text comparison covers wording, source excerpts, carets, notes, help, fix-it display and
summaries.  Further checks: the JSON records meet the semantic contract, every record has a stable
id, the exit status agrees between the text, narrated and JSON runs, and a repaired or intentional
example is silent.  A case with a `known-gap` for its target must still miss its contract (a
diagnostic improvement removes the gap after the new text is reviewed); one without must meet it.
The link story builds the three programs with vcc and links them with vlink and the host C runtime;
the broken one must fail with `link-error.txt`.  (That the JSON records rebuild the text and that
the SARIF is well formed is `bench/vcc-mutate.py --formats`, with `bench/diag-render.py` and
`bench/sarif-check.py`.)  Compile acceptance does not prove runtime behavior for every input or
allocation failure.
