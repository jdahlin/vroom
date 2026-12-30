# Warnings as errors: `-Werror`

`-Werror` makes the build fail when the compiler has a warning. Projects use it to keep warnings from piling up until nobody reads them.

```console
$ v++ -Wall -Werror -c total.cpp
total.cpp:3:7: error: unused variable 'limit' [-Werror,-Wunused-variable]
    3 |   int limit = 100;
      |       ^
1 error generated.
```

`-Werror` doesn't turn any warnings on. Combine it with `-Wall`, or with the warnings you care about.

## Choose which warnings are errors

You can name a single warning. This fails for unused variables and leaves other warnings alone:

```sh
v++ -Wall -Werror=unused-variable -c total.cpp
```

The other way around, this makes every warning an error except that one:

```sh
v++ -Wall -Werror -Wno-error=unused-variable -c total.cpp
```

The name to use is the last one in the brackets at the end of the message, without `-W`.

## When others build your project

A different compiler, or a later version of the same one, has different warnings. If `-Werror` is always on, your project can stop building for someone who changed nothing. Turn it on in your own builds and in CI, and leave it out of what you ship.

That also applies when you move a project from clang to `v++`. Options that `v++` accepts without implementing give a warning, and `-Werror` makes it an error. Add `-Wno-unused-command-line-argument` if that gets in your way.
