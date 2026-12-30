# Warnings

A warning points at code that's allowed but is probably a mistake. The name in brackets at the end is the warning's name:

```console
parse.cpp:3:7: warning: unused variable 'limit' [-Wunused-variable]
```

Use it to turn the warning on (`-Wunused-variable`) or off (`-Wno-unused-variable`). `-Wall` turns on a set that suits most code, `-Wextra` adds more, and `-w` silences everything. If two options disagree, the later one wins.

`v++` knows the names of clang's warnings, but doesn't give all of them. In C++ most are still missing, including common ones such as a missing `return`. A clean build with `v++ -Wall` therefore tells you less than one with clang.

These have a page with an example and a way to fix it:

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wconstant-conversion`](warnings/constant-conversion.md) | a constant too large for its type | on by default | on by default |
| [`-Wparentheses`](warnings/parentheses.md) | `=` where you probably meant `==` | on by default | not yet |
| [`-Wreturn-type`](warnings/return-type.md) | a function that can end without a `return` | on by default | not yet |
| [`-Wunused-variable`](warnings/unused-variable.md) | a variable you never use | with `-Wall` | with `-Wall` |

To make warnings stop the build, see [Warnings as errors](options/werror.md).
