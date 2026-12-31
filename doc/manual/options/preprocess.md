# Preprocess only: `-E`

`-E` runs the preprocessor and prints what the compiler would see: every header pasted in and every macro replaced. It's the quickest way to find out what a macro turns into, or which definition of a name you got.

```cpp
#define GREETING "hi"
// say it
const char *text = GREETING;
```

```console
$ v++ -E -P greeting.cpp
const char *text = "hi";
```

`-P` leaves out the lines that start with `#` and say which file the text came from. Keep them when you save the output to compile it later, because the messages then point at the original files. Add `-C` to keep comments.

## List macros

`-dM` prints the macros instead of the source, with the compiler's own among them. This shows whether a feature is on:

```console
$ v++ -E -dM -x c++ /dev/null | grep __cplusplus
#define __cplusplus 202002L
```

`-dD` prints both the source and the `#define` lines. To leave out most of the compiler's own macros, add `-undef`.

`-CC` and `-traditional-cpp` give an error.
