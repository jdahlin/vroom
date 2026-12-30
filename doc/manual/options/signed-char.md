# Is `char` signed: `-fsigned-char` and `-funsigned-char`

C and C++ leave it to each system whether a plain `char` can be negative. On x86-64 and on macOS it can, and on arm64 Linux it can't. These options choose for you, so that a program does the same everywhere.

```cpp
#include <cstdio>

int main() {
  char c = '\xc8';
  std::printf("%d\n", c);
}
```

On x86-64 this prints -56. With `-funsigned-char` it prints 200.

The difference matters when you compare a `char` with a number or use it as an index. In your own code, it's safer to write `signed char` or `unsigned char` where it matters. The options help with code that was written for one kind and breaks on the other.
