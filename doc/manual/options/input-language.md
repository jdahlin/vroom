# Language of the input: `-x`

`-x` tells `v++` which language the files after it are in, whatever their names say. The most common use is C:

```sh
v++ -x c hello.c -o hello
```

`v++` is a C++ compiler first, so it reads even a `.c` file as C++. You also need `-x` when the source comes from a pipe, since that has no name at all:

```sh
echo 'int main() {}' | v++ -x c++ - -o empty
```

The option applies to every file that follows, until the next `-x`. `-x none` goes back to deciding by the name.

| Language | What it's for |
| --- | --- |
| `c`, `c++` | source files |
| `c-header`, `c++-header` | a header to [precompile](precompiled-header.md) |
| `c++-module` | a [module](modules.md) interface |
| `cpp-output`, `c++-cpp-output` | source that has been through `-E` |
| `assembler`, `assembler-with-cpp` | assembly, without or with the preprocessor |
| `rust` | [Rust](rust.md) |
