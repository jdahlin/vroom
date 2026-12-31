# Check without compiling: `-fsyntax-only`

`-fsyntax-only` finds the errors in a file and writes nothing. It's faster than a full compile, which makes it handy in an editor or a commit hook.

```console
$ v++ -fsyntax-only total.cpp
total.cpp:1:18: error: use of undeclared identifier 'x' [basic.lookup.unqual]
    1 | int f() { return x; }
      |                  ^
1 error generated.
```

Despite the name, it checks types and templates too, as far as a normal compile does. A few errors come later, while `v++` generates code, and those you only see without this option.
