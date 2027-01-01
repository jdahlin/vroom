# Call to an undeclared function: `-Wimplicit-function-declaration`

You call a function that hasn't been declared.

```c
double root(double x) { return sqrt(x); }
```

```console
$ v++ -x c -c root.c
root.c:1:32: error: call to undeclared library function 'sqrt' with type 'double (double)'; ISO C99 and later do not support implicit function declarations [-Wimplicit-function-declaration]
    1 | double root(double x) { return sqrt(x); }
      |                                ^ include the header <math.h> or explicitly provide a declaration for 'sqrt'
      | #include <math.h>

root.c:1:32: note: include the header <math.h> or explicitly provide a declaration for 'sqrt'
1 error generated.
```

Until 1999, C guessed that such a function returns an `int`. For `sqrt` that guess gives you nonsense. Include the header that declares it:

```c
#include <math.h>

double root(double x) { return sqrt(x); }
```

For a function of the C library, the message names the header. If the name is close to one of your own functions, a note asks whether you meant that one. Otherwise put a declaration in a header, or define the function before the one that calls it. If the name is right and still isn't found, it may be hidden behind a macro such as `_GNU_SOURCE`.

With `-std=c89`, the guess is allowed, and `v++` only mentions it for functions of the C library unless you ask for `-Wimplicit-function-declaration`. [Call to an undeclared function](../../diag/ext_implicit_function_decl_c99.md) has more examples.

## Turn it on or off

In C, it's an error by default. `-Wno-error=implicit-function-declaration` makes it a warning. `-Wno-implicit-function-declaration` accepts the code without a word.
