# Show the steps: `-v` and `-###`

`-v` prints what `v++` found and what it does. Look here first when it picks the wrong headers or library.

```console
$ v++ -v hello.cpp -o hello
Target: x86_64-unknown-linux-gnu
Selected GCC installation: /usr/lib/gcc/x86_64-linux-gnu/15
#include <...> search starts here:
 /usr/lib/gcc/x86_64-linux-gnu/15/../../../../include/c++/15
 /usr/local/include
 /usr/include/x86_64-linux-gnu
```

This is a part of the output. The list of directories is the order in which `v++` looks for headers, and the first match wins.

`-###` prints the same and then stops, without compiling anything.
