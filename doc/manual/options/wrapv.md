# Wrapping arithmetic: `-fwrapv`

In C and C++, a signed integer that grows too large has no defined result. The optimizer relies on that: it assumes overflow never happens. `-fwrapv` takes the assumption away, and makes signed integers wrap around to the smallest value, as unsigned ones wrap to zero.

The difference shows in code that tries to detect an overflow after the fact:

```cpp
#include <climits>
#include <cstdio>

bool next_is_bigger(int n) {
  return n + 1 > n;
}

int main() {
  std::printf("%d\n", next_is_bigger(INT_MAX));
}
```

```console
$ v++ -O2 overflow.cpp -o overflow
$ ./overflow
1
$ v++ -O2 -fwrapv overflow.cpp -o overflow
$ ./overflow
0
```

Without the option, `v++` reasons that `n + 1` is always greater than `n`, and the function returns true. With it, `INT_MAX + 1` is `INT_MIN`, and the answer is false.

Use `-fwrapv` for older code that was written with wrapping in mind. In new code, compare before you add (`n < INT_MAX`), or use an unsigned type. Then the program is right whichever options someone builds it with.

`-fwrapv-pointer` does the same for address arithmetic. `-ftrapv`, which should stop the program at an overflow, has no effect in `v++`, and you get a warning.
