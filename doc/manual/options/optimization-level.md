# Optimization level: `-O`

`-O` decides how hard `v++` works to make the program fast. More work means a longer compile and a program that's harder to debug.

| Option | When to use it |
| --- | --- |
| `-O0` | while you write and debug; this is the default |
| `-O1`, `-Og` | when `-O0` is too slow to test with |
| `-O2` | for programs you ship |
| `-O3` | the same as `-O2` in `v++` |
| `-Os` | almost the same as `-O2` in `v++` |
| `-Oz` | when size matters more than speed |
| `-Ofast` | `-O3` with [`-ffast-math`](fast-math.md) |

To see the difference in size, take a function that adds up an array. It compiles to 132 bytes at `-O0`, 80 at `-O1`, and 207 at `-O2`. The last is the largest because `v++` handles several elements at a time there and needs extra code for the ones left over. `-Oz` skips that and gets back to 80.

If you give several levels, the last one counts.

Optimization can make a hidden bug visible. When a program works at `-O0` and fails at `-O2`, the usual reason is code with undefined behavior, such as a variable that was never set. It could also be a bug in `v++`; [Known problems](../problems.md) says how to report one.

[Optimization levels](../../OPTIMIZATION.md) describes what happens at each level.
