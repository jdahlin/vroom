# Loops without effect: `-fno-finite-loops`

C++ lets the compiler assume that a loop ends. If the loop also has no effect, `v++` removes it:

```cpp
int f(unsigned n) {
  while (n != 1)
    n = n % 2 ? 3 * n + 1 : n / 2;
  return 7;
}
```

At `-O2`, this function returns 7 straight away, although nobody has proved that the loop ends for every `n`. With `-fno-finite-loops`, it runs the loop first.

You need the option if your program waits in an empty loop on purpose. It's usually better to say what you wait for, by reading a `volatile` or atomic variable in the loop. `v++` never removes such a loop.
