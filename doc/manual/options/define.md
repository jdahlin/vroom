# Macros: `-D` and `-U`

`-D` defines a macro as if the source began with a `#define`. It's how you pass settings from the build to the code.

```sh
v++ -DFEATURE -DLIMIT=10 '-DVERSION="1.2"' main.cpp -o main
```

A macro without a value becomes 1, so `-DFEATURE` works with both `#ifdef FEATURE` and `#if FEATURE`. To pass a string, the quotation marks have to reach the compiler, which is why the last one is in single quotes.

`-U` removes a macro, such as one that the compiler defines itself:

```sh
v++ -Ulinux main.cpp -o main
```

If you give several for the same name, the last one counts. A `#define` in the source comes later still.
