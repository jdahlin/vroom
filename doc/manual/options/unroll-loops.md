# Unrolled loops: `-funroll-loops`

An unrolled loop does the work of several rounds before it jumps back, so it spends less time on counting. `v++` does this for small loops at `-O2`, when it knows at the start how many rounds there are.

`-fno-unroll-loops` turns it off and makes the program smaller. `-funroll-loops` asks for it at other levels, but makes no difference at `-O1`.

Unrolling and [vectorizing](vectorize.md) are separate. If you turn off only one of them, `v++` may still do the other to the same loop.
