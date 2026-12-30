# Unknown `#pragma`: `-Wunknown-pragmas`

You use a `#pragma` that `v++` doesn't know, so it has no effect.

```cpp
#pragma optimise("fast")

int total;
```

```console
$ v++ -Wall -c loop.cpp
loop.cpp:1:9: warning: unknown pragma ignored [-Wunknown-pragmas]
    1 | #pragma optimise("fast")
      |         ^
1 warning generated.
```

It may be a spelling mistake, or meant for another compiler. In the second case, only show it to that one:

```cpp
#ifdef _MSC_VER
#pragma optimize("t", on)
#endif

int total;
```

A mistake in `#pragma clang diagnostic` has the same name, and you get it without `-Wall`.

## Turn it on or off

In C++, `-Wall` turns it on, or `-Wunknown-pragmas` alone. `-Wno-unknown-pragmas` turns it off. In C, `v++` doesn't give it.
