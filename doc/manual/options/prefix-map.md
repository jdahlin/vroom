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

The debug information that [`-g`](debug-info.md) writes has paths too. `-fdebug-prefix-map=OLD=NEW` replaces the start of those, and `-ffile-prefix-map=OLD=NEW` does both. That's the one you usually want:

```sh
v++ -g -ffile-prefix-map=$PWD=. main.cpp -o main
```

You can give each of these options more than once. If several fit a path, the last one counts.

`-fdebug-compilation-dir=DIR` sets the directory that the debug information says the build ran in.
