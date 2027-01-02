# Where functions start: `-falign-functions`

`-falign-functions=N` starts each function at a multiple of `N` bytes. If `N` isn't a power of two, `v++` uses the next one, so 24 becomes 32. The default is 16. On arm64 it's 4 with `-O0`, `-Os`, and `-Oz`.

It's mostly for measuring. A change in one function moves all those after it, and that alone can make a loop faster or slower. With `-falign-functions=64`, each function begins in its own cache line, and two versions of a program are easier to compare.

A smaller number than 16 has no effect on x86-64.
