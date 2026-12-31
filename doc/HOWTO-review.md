# Handling review comments

CodeRabbit no longer reviews by itself here (its free reviews need a repository with
10 stars; its comment on the PR says so and has a "Trigger review" box).  When a PR
does have a review, from it or from a person, read every comment before merging
and handle each one in a single pass.  Don't start an
argument in the thread.
- **Fix** (in this PR, with a test when it is code): a correctness bug, a
  missed error or cleanup path, a crash on bad input, a doc or plan status
  the change made untrue, a harness that would pass on failure.  Before you
  fix it, check the claim against the code (or against clang, for compiler
  behaviour): the reviewer may be wrong.
- **Decline** with a one-line reply giving the reason: anything that goes
  against [AGENTS.md](../AGENTS.md) or `doc/` (C++ library headers outside
  `vtest --check std-headers`'s allowlist, an off switch for what
  clang does, defensive checks of invariants the code already guarantees,
  diverging from clang's behaviour), style the formatter or `vtest --check lint`
  already decides, and speculative refactors.
- **Follow-up**: a valid point outside the PR's scope goes to an issue or
  the step's plan, and the reply names where.  Don't grow the PR for it.
- Resolve each thread after the fix is pushed or the reply is posted.
  Mention the fixes in the commit message ("CodeRabbit on #N").
- Comments on a docs-only or harness-only PR never block it: fix the real
  ones and merge.
