# `and`, `or`, and `not` as ordinary names: `-fno-operator-names`

In C++, you can write `and` for `&&`, `or` for `||`, and `not` for `!`. That makes them words of the language, so nothing else can have those names. C code sometimes uses them:

```cpp
bool and(bool a, bool b) { return a && b; }
```

```console
$ v++ -c logic.cpp
logic.cpp:1:10: error: expected a declarator ([dcl.decl])
    1 | bool and(bool a, bool b) { return a && b; }
      |          ^
1 error generated.
```

With `-fno-operator-names`, they're names like any others, and the function compiles. The same goes for `xor`, `bitand`, `bitor`, `compl`, `and_eq`, `or_eq`, `xor_eq`, and `not_eq`.

Code that uses them as operators then stops compiling, and that can be a header from somebody else. If you can, rename the function instead.
