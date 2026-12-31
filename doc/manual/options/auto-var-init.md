# Variables without a value: `-ftrivial-auto-var-init`

`-ftrivial-auto-var-init=zero` sets every local variable to zero if your code doesn't give it a value. Reading such a variable is still a mistake, but the program then behaves the same each time, and can't leak what was in memory before.

```cpp
int x;
std::printf("%d\n", x);  // always 0
```

Large projects ship with this on, because it stops a whole class of security holes at a small cost. The cost shows mostly in functions with large local arrays. You can exclude one with `__attribute__((uninitialized))`.

Don't start to rely on the zeros. The code is still wrong for everyone who builds without the option.

`=pattern` fills variables with a conspicuous value in clang, which helps you find the mistakes. In `v++` it does nothing and gives a warning.
