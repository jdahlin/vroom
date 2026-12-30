# Old meaning of `inline`: `-fgnu89-inline`

GCC had `inline` before the C standard did, and gave it the opposite meaning in one respect. In C99, a plain `inline` function in a file doesn't produce a function that other files can call. In the older GNU C, it does.

`-fgnu89-inline` chooses the old meaning. If you compile C code from the 1990s and the linker complains about an undefined symbol that's defined as `inline`, try it.

It only applies to C. In new code, `static inline` means the same under both rules.
