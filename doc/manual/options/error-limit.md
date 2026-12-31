# Number of errors: `-ferror-limit`

`-ferror-limit=N` stops after `N` errors. After a missing header, the first message is often the only one that matters, and the rest follow from it.

```sh
v++ -ferror-limit=1 -c main.cpp
```

Without the option, `v++` stops after 19 errors, as `clang` does. The last message then says so:

```console
fatal error: too many errors emitted, stopping now [-ferror-limit=]
20 errors generated.
```

`-ferror-limit=0` shows every error. A template that goes wrong in each step of a long recursion can then print a very large number of them.
