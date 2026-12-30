# Exceptions: `-fno-exceptions`

`-fno-exceptions` compiles C++ without support for exceptions. Programs get smaller, because the compiler no longer has to describe how to clean up after a call that throws. Many embedded and game projects build this way.

Code that throws is then an error:

```console
$ v++ -fno-exceptions -c parse.cpp
parse.cpp:3:5: error: cannot use 'throw' with exceptions disabled [except.pre]
    3 |     throw n;
      |     ^
1 error generated.
```

The standard library still compiles. Where it would throw, such as in `std::vector::at`, the program stops instead.

Use the same setting for all of your own code. An exception that has to pass through a function compiled without support ends the program.

## If the code has `throw` in it

`-fignore-exceptions` accepts `try` and `throw` but makes no handlers. It helps when you compile code you can't change for a system without exceptions, as long as nothing really throws.

## WebAssembly

For WebAssembly, add `-fwasm-exceptions` to use exceptions. It's the only kind `v++` supports there; the older kind, which goes through JavaScript, gives an error.
