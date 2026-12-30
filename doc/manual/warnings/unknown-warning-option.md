# Unknown warning: `-Wunknown-warning-option`

You've given a `-W` option with a name that `v++` doesn't know.

```cpp
int main() {}
```

```console
$ v++ -Wunused-varable -c main.cpp
v++: warning: unknown warning option '-Wunused-varable' [-Wunknown-warning-option]
```

Check the spelling. If the name is right, the warning may belong to GCC only. Leave it out when you compile with `v++`, or add `-Wno-unknown-warning-option`.

You get this for unknown `-Wno-` names too, which GCC doesn't mention. In C++, you also get it for an unknown name in `#pragma clang diagnostic ignored`.
