# Building and testing

This is part of the manual now:

- [Build vroom](manual/development/building.md): commands, presets, options, Windows
- [Run the tests](manual/development/testing.md), and [TESTING.md](TESTING.md) for every detail

How fast `v++` from the `release` preset is against `vcc`, medians of 11 alternating runs on one x86-64 CPU (2026-12-23):

| Input | Cycles, `vcc` | Cycles, `release` | |
|---|---|---|---|
| eight libstdc++ headers, `-fsyntax-only` | 900M | 700M | -22% |
| Stockfish `search.cpp`, `-fsyntax-only` | 2854M | 2134M | -25% |
| Stockfish `search.cpp`, `-O2 -c` | 3506M | 2766M | -21% |
| SQLite (C), `-O2 -c` | 4323M | 4185M | -3% |

The objects are the same. `v++` from scratch took 47 s against 72 s, and after a change to a file whose functions many others call 1.5 s against 8.4 s.
