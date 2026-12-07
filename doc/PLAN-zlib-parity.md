# zlib at clang's speed: state and the next allocator step

State 2026-12-07, branch `zlib/integration`, x86-64 (Ryzen 7 9700X),
`bench/zlib/run.py`.  vcc `-O3` against clang `-O2 -fno-strict-aliasing` (VIR
has no type-based aliasing, decision of 2026-11-11 in PLAN-vir.md):

| row | ratio |
|---|---|
| adler32, deflate-9 | 1.00 |
| deflate-6 | 1.03 |
| deflate-1 | 1.07 |
| crc32 | 1.09 |
| inflate (1, 6, 9) | 1.10-1.11 |
| total | 1.02 |

Re-measured 2026-12-07 after the later changes (best of 7): adler32 and
deflate-9 1.00, deflate-6 1.05, inflate (1, 6, 9) and crc32 1.09, deflate-1
1.10, total 1.03 (gcc 1.03).

## Evidence

`inflate_fast`, executed instructions of one level-6 run (callgrind, before
the shift and load changes): vcc 391M, clang 224M; register copies 117M against
20M, stack loads 55M against 5M, unconditional jumps 10M against 2M; branches
and other loads and stores about equal.

What did not move it, all measured and reverted:

- block-entry register votes and predecessor choice (5 variants);
- keeping long-lived values out of `rcx` (391M -> 389M);
- eviction choice: next-use distance, loop penalty, preferring stored values
  (zbench's instructions within 0.01 %);
- loop preload and header drop rules (the same or 1-4 % more).

Cycle counts vary by about 9 % between runs of one binary on this machine:
compare exact counts, and time only back to back.

## Hypothesis (not prototyped)

A value has one location from where it is evicted.  A use on a rarely run path
of a loop (inflate's window copies, longest_match's improved match) therefore
decides for the common path too.  Splitting would keep the value in a register
on the common path and store and reload it around the rare one.

## Steps

1. Measure first: for each reload that runs in `inflate_fast`, which eviction
   caused it and on which path (`-fvir-map` sites with callgrind counts).  Stop
   if most are not caused by rare-path uses.
2. A static block frequency (loop depth, forward branches halved, `cold`).
3. Evict by frequency-weighted next use; place the reload on the edge back to
   the common path.  The checker (`-fvir-check`) already verifies edges.
4. Gate: exact instruction counts of zlib, SQLite speedtest1 and the kernel
   sample (`bench/record-passes.py` inputs), compile time
   (`bench/vir-alloc.py time`).

## Step 1 result (2026-12-07)

The main loop of `inflate_fast` peaks at 19 values with 14 registers.  It was
entered with whatever was in registers.  Swapping in the values read on every
iteration (`alloc_loop_header_hot_swap`): inflate_fast stack loads 148M -> 112M,
zbench instructions 57828M -> 56401M, time unchanged.  Next: the body evicts a
hot value again for a nearer use on a rare path (the hot-loop-values.vir dump
shows it); weigh next use by whether it is on every iteration.

## Spill weights in eviction (2026-12-07, reverted)

Static block frequency (loop header x10, successors split evenly), weight =
frequency-weighted uses.  zbench instructions against 56401M: distance/weight
57109M, square root of distance/weight 60262M, weight only 61724M; no cycle
gain (distance/square root of weight did not link and was not measured).
Weighting alone does not help while an evicted value stays in memory from there
on; clang's other ingredient, splitting live ranges, is not tried.

## Where inflate_fast's copies come from (2026-12-07)

One level-1 run, vcc 1026M instructions against clang's 690M.  Executed
allocator edits (`-fvir-probe`): reload 50M, move 58M, exchange 14M, store 11M,
swap 8M, rematerialize 5M.  Register copies are 248M (clang 64M), 149M of them
followed by another `mov`: runs of copies, more than the allocator's move edits
explain.  Not yet established which code emits the rest; block-argument copies
are the first suspect.  Check that before designing live-range splitting.

Checked: the hottest run is the main loop's back edge (10 moves and reloads,
13.8M times, 124M of the 1026M): the body leaves values in other places than
the header expects.  A `br` argument is already hinted to its block parameter's
register (`ax.hint`), so a hint alone does not hold under this pressure.  The
design question is how header and latch agree, e.g. a second allocation pass
over a loop that starts from where the first one ended.  Not tried.

## Second allocation run from the latch (2026-12-07, reverted)

Allocate twice; in the second run each loop header takes the registers the
first run's latch left.  Instructions, `inflate_fast` (level 1) and all of
zbench, against 1025.7M and 5718M: both parameters and live-ins 1080.1M and
5768M; parameters only 1036.6M and 5725M; live-ins only 1031.3M and 5724M.
Where the latch leaves a value is a result of the body's evictions, not a
better place to start from.  What is left is splitting live ranges, an
allocator redesign.

## crc32's table offsets (2026-12-07, not done)

Each braid table's address is one `lea` shared by five loads.  Folding the
offset into the loads needs a base+index+displacement form from two `ptradd`s;
the `lea`s are off the critical path, so no time gain is expected.

## Design proposal: splitting around rare paths (not started)

Today `evict` leaves a value in its slot until a later use fetches it, so an
eviction made for a rare block is paid on the way back to the common one.  The
smallest form of splitting that fits the one forward pass:

1. A block of a loop is rare when it does not dominate the loop's latch.
2. Entering the first rare block of a region, remember the register state.
3. At the edges that join the common path again, restore it: `conform` already
   emits the moves and reloads of an edge, so the reloads land on the rare
   path.  The change is which state wins at the join (today the predecessor
   with most live-in values; it would be the common one).

Reject it first, without allocator code: count with `-fvir-map` and callgrind
how many of `inflate_fast`'s executed reloads (50M of 1026M instructions) come
from an eviction in a rare block.  Below about half, the most it can save does
not reach 1x on inflate and it is not worth building.  The reloads alone are
5 % of the function against a gap of 49 %, so splitting cannot reach clang's
instruction count by itself.

## Open

- Which vcc level a zlib gate measures (zlib's own build uses `-O3`; vcc
  vectorizes only there).
- `-fstrict-aliasing` as an opt-in flag: about 2 % on deflate.
