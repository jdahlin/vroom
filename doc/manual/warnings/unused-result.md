# Ignored result of a function: `-Wunused-result`

You've called a function and ignored what it returned, but whoever wrote it says that you have to look.

```cpp
[[nodiscard]] bool write_file(const char *name);

void save() { write_file("notes.txt"); }
```

```console
$ v++ -c save.cpp
save.cpp:3:15: warning: ignoring return value of function declared with 'nodiscard' attribute [-Wunused-result]
    3 | void save() { write_file("notes.txt"); }
      |               ^
1 warning generated.
```

The mark is there because ignoring the value is usually a bug. It can be an error that you'd miss, or something that you have to release. Use the result:

```cpp
#include <stdexcept>

[[nodiscard]] bool write_file(const char *name);

void save() {
  if (!write_file("notes.txt"))
    throw std::runtime_error("cannot write notes.txt");
}
```

If you're sure that it doesn't matter, write `(void)write_file("notes.txt");`. In C++, a comment about why helps the next reader.

You can mark your own functions with `[[nodiscard]]`, or `__attribute__((warn_unused_result))` in older C. Add a reason, as in `[[nodiscard("check for errors")]]`, and the message shows it. A whole class can be marked too. `v++` then warns wherever a function returns it, but names that warning `-Wunused-value`, where clang says `-Wunused-result`.

## Turn it on or off

It's on by default in C and C++. `-Wno-unused-result` turns it off.
