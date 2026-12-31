# Enumeration of an `_Atomic` type: `-Wunderlying-atomic-qualifier-ignored`

You ask for an enumeration whose type is atomic.

```cpp
enum State : _Atomic(int) { off, on };
```

```console
$ v++ -c state.cpp
state.cpp:1:14: error: '_Atomic' qualifier ignored; operations involving the enumeration type will be non-atomic [-Wunderlying-atomic-qualifier-ignored]
    1 | enum State : _Atomic(int) { off, on };
      |              ^
1 error generated.
```

An enumeration isn't atomic, so `_Atomic` would have no effect. Make the variable atomic:

```cpp
enum State : int { off, on };

_Atomic(State) current;
```

## Turn it on or off

In C++, it's an error by default. `-Wno-error=underlying-atomic-qualifier-ignored` makes it a warning. `-Wno-underlying-atomic-qualifier-ignored` accepts the code without a word. In C, it's always an error.
