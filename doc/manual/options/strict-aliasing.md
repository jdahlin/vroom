# Pointers of different types: `-fno-strict-aliasing`

The language says that an `int` and a `float` can't be in the same place in memory. From `-O1` on, `v++` uses that rule to skip loads. `-fno-strict-aliasing` tells it not to.

```cpp
int f(int *count, float *value) {
  *count = 1;
  *value = 0;
  return *count;
}
```

Normally `f` returns 1 without looking, since a write to a `float` can't change an `int`. With the option it reads `*count` again.

The difference matters if the two pointers do lead to the same place, as in code that looks at the bits of a `float` through an `int *`. Such code is wrong by the standard, but there's a lot of it, and the Linux kernel is always built with this option.

In your own code, use `std::bit_cast` to get at the bits, or `memcpy` before C++20. `std::bit_cast` costs one instruction or none.

When you compile for Windows with Microsoft's ABI, `v++` doesn't make the assumption in the first place.
