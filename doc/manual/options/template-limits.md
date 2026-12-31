# Limits on compile-time work: `-ftemplate-depth` and `-fconstexpr-steps`

A template that uses itself, or a `constexpr` function with an endless loop, could keep the compiler busy forever. `v++` stops at a limit, and these options move it.

```console
$ v++ -c table.cpp
table.cpp:2:15: error: constexpr variable 'big' must be initialized by a constant expression [dcl.constexpr]
table.cpp:1:65: note: constexpr evaluation hit maximum step limit; possible infinite loop?
```

| Option | Limits |
| --- | --- |
| `-ftemplate-depth=N` | how deep templates can use each other; 1024 by default |
| `-fconstexpr-depth=N` | how deep `constexpr` calls can go |
| `-fconstexpr-steps=N` | how much work one constant can take |

`-fbracket-depth=N` is accepted and changes nothing: how deep brackets and expressions can nest is fixed in `v++`, at more than the 256 that `clang` starts with.

Before you raise a limit, make sure that the code ends at all. A missing case that stops a recursion is the usual cause. If it does end, a table that takes millions of steps to compute may be better off generated before the build.
