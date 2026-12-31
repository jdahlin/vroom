# Run-time type information: `-fno-rtti`

`-fno-rtti` leaves out the data behind `typeid` and `dynamic_cast`. Each class with virtual functions gets a little smaller. If your program uses neither, you can turn it off.

**`v++` doesn't check that you kept that promise.** With clang, a `dynamic_cast` or `typeid` that needs the data is an error under `-fno-rtti`. `v++` compiles it, and the program can crash when it gets there.

Until that's fixed, search your code for `dynamic_cast` and `typeid` before you use this option, or build it once with clang.

Exceptions work without it, since `v++` keeps the type information of what you throw.
