# Modules: `--precompile` and `-fmodule-file`

A C++20 module is compiled once, and other files import the result instead of reading a header. The result is a `.pcm` file, and these options make and find it.

Here's a module, `math.cppm`:

```cpp
export module math;
export int add(int a, int b) { return a + b; }
```

And a program that uses it:

```cpp
import math;
int main() { return add(2, 3); }
```

Compile the module first. This writes both the object file and the file that importers read:

```sh
v++ -fmodule-output=math.pcm -c math.cppm -o math.o
v++ -fprebuilt-module-path=. main.cpp math.o -o program
```

`-fprebuilt-module-path` names a directory to look in. With `-fmodule-file=math=math.pcm` you can point to one file instead. If you want only the `.pcm`, use `--precompile`.

If a module can't be found, check the order: it has to be compiled before the files that import it.

## Limits

`import std` and header units, such as `import <vector>`, don't work yet. A module can include ordinary headers in its first part, after a line that says `module;`.
