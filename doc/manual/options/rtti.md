# Run-time type information: `-fno-rtti`

`-fno-rtti` leaves out the data behind `typeid` and `dynamic_cast`. Each class with virtual functions gets a little smaller. If your program uses neither, you can turn it off.

A `typeid`, or a `dynamic_cast` that needs the data, is then an error. A `dynamic_cast` to `void *` or to a base class still works.

Exceptions work without it, since `v++` keeps the type information of what you throw.
