# Link-time optimization: `-flto`

Normally `v++` sees one source file at a time and can't inline a function from another. With `-flto`, it finishes the work when it links, and then it knows the whole program.

```cpp
// square.cpp
int square(int n) { return n * n; }

// main.cpp
int square(int);
int main() { return square(5); }
```

Without `-flto`, `main` calls `square`. With it, `main` returns 25 and makes no call:

```sh
v++ -O2 -flto main.cpp square.cpp -o program
```

If you compile and link in separate steps, use `-flto` and the same `-O` level in both. You can combine C and C++ files.

The object files hold vroom's own format instead of machine code, so only vroom's linker can read them. Don't ship a static library made with `-flto`.

`-flto=thin`, `-flto=full`, and `-flto=auto` all do the same as `-flto`.

## Limits

It works on Linux. For macOS, Windows, and WebAssembly you get a warning and an ordinary object file.
