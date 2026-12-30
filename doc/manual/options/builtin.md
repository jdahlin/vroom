# Ordinary library functions: `-fno-builtin`

`v++` knows what the functions of the C library do. It can work out `strlen("four")` while compiling, and never makes the call. `-fno-builtin` turns that off, and every call goes to the library.

You need this when you replace a library function and want your version called, for example to count allocations or to test the replacement itself.

To turn it off for one function, name it:

```sh
v++ -O2 -fno-builtin-strlen -c text.cpp
```

You can always ask for the compiler's own version by writing `__builtin_strlen`.
