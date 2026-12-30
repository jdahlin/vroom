# Paths in the program: `-fmacro-prefix-map` and others

A program can contain the path of its source, for example where it uses `__FILE__` or `assert`. That gives away the name of your home directory, and it makes two builds of the same source differ if they were made in different places. `-fmacro-prefix-map=OLD=NEW` replaces the start of the path:

```cpp
#include <cstdio>

int main() {
  std::puts(__FILE__);
}
```

```console
$ v++ -fmacro-prefix-map=/home/ada/project=/src /home/ada/project/main.cpp -o main
$ ./main
/src/main.cpp
```

## Debug information

`v++` can't replace paths in debug information yet. `-fdebug-prefix-map` gives a warning and does nothing. `-ffile-prefix-map`, which should do both, replaces only `__FILE__`.

What you can set is the directory that the debug information says the build ran in, with `-fdebug-compilation-dir=DIR`. If you also compile with relative paths, that's enough to keep the real location out of the program.
