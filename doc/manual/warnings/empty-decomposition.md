# Small extensions of C++: `-Wempty-decomposition`

You use a form that clang and `v++` accept, but that isn't in the standard. These are rare.

```cpp
struct Nothing {};

void f(Nothing n) { auto [] = n; }
```

```console
$ v++ -c empty.cpp
empty.cpp:3:27: warning: ISO C++17 does not allow a structured binding group to be empty [-Wempty-decomposition]
    3 | void f(Nothing n) { auto [] = n; }
      |                           ^
1 warning generated.
```

| Warning | Reports |
| --- | --- |
| `-Wempty-decomposition` | a structured binding without names, `auto [] = n;` |
| `-Wcxx-attribute-extension` | an attribute on a `using` declaration |
| `-Wnested-anon-types` | a structure or union without a name inside another one; needs `-pedantic` |
| `-Wanonymous-pack-parens` | a parameter pack in parentheses without a name |

Each can be left out or written another way. Here, the line does nothing and can go.

## Turn it on or off

In C++, it's on by default. `-Wno-empty-decomposition` turns it off.
