# Checks while the program runs: `-fsanitize`

Sanitizers add checks to a program that catch mistakes when they happen. `v++` has one so far, `array-bounds`, which stops the program when an index is outside an array of known size.

```cpp
int main(int argc, char **argv) {
  int a[4] = {1, 2, 3, 4};
  return a[argc + 3];
}
```

```sh
v++ -fsanitize=array-bounds -fsanitize-trap=array-bounds main.cpp -o main
```

You need both options. The second says that the program should stop at once, without a message, and that's the only way `v++` can do it. In a debugger, you see the line where it happened.

The check knows the size only when the array itself is in view. It doesn't cover pointers, or arrays from `new`.

## The other sanitizers

`-fsanitize=address`, `undefined`, `thread`, `memory`, and the rest give a warning and check nothing. Build with clang or GCC to use them. As they find problems in your code and not in the compiler, that's worth doing even if you ship with `v++`.
