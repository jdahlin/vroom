# Experiment: how close to FTLC on index-cpp

Throwaway code on the branch `hack/fast-sema`; this file is what to keep from it.
index-cpp, C++17, `-O2 -c`, on a shared machine, one or two runs each.  FTLC's own
numbers, at `-O3`: 1.38 s with one thread, 0.48 s with six.

| v++ | seconds |
|---|---|
| one process, one thread | 3.85-3.92 |
| one process, six code generation threads | 2.02 |
| six processes, each a part of the unit | 1.54-1.55 |
| the same, a part with over 1500 waiting instantiations forked in 2 / 4 / 6 | 1.46 / 1.27-1.34 / 1.50 |

The binary is built with ThinLTO, `-march=native` and the front end's internal checks off,
and has the library trait shortcuts below.  Linking the parts takes another 0.06 s.

## Parts
- Each process analyses every declaration and only its share of the bodies; inline
  functions of system headers wait until used.  Each function and variable of the main
  file has one owner; those of internal linkage get global symbols so parts can refer to
  each other's.  Not solved: such names can clash with another unit's.
- At the end of the unit a part may fork: each child takes a share of the waiting
  instantiations.  Closures of functions given away must still be numbered, or the
  names differ between the children.
- The parts link without duplicate definitions, and the program passes its 350 tests.
- It costs CPU: 5.8 s in six parts, 7.0 s with the forks, against 3.9 s in one process.
- The limit is one part, where one function holds a table of 350 lambdas that each
  make another class: 1.06 s alone with four forks, 0.72 s of it the front end.

## Front end, one thread
- One check for each record read: 3 % fewer cycles.  The checks that are left cost 14 %.
- `std::__and_`, `std::__or_` and the library's completeness assertions answered
  directly, with the checks off: 5.76 to 5.37 G cycles; the object is the same.
- Candidates that deduction rejects take 0.36 G ticks, the most a cache of overload
  resolution's winners could save by skipping them; it was not written.
- A bump allocator and huge pages: at most 3 %, not worth it.

## Where one thread's time goes
| Up to | seconds |
|---|---|
| the front end (`-fsyntax-only`) | 0.94 |
| an object at `-O0` | 2.34 |
| at `-O1` | 3.71 |
| at `-O2` | 3.83 |

So the front end is a quarter of `-O2`.  Without it the rest, 2.9 s, is still twice
FTLC's 1.38 s for everything.  With six code generation threads it is half: 0.94 of
1.95 s.  Neither profile has a hot spot: no function has over 2.6 % of the front end,
and `canon_dominated`, the largest at `-O2`, has 5.4 % of that.

No test suite has run on this branch.
