# Options from a file: `@FILE`

`@FILE` reads more options from a file. Build systems use it when a command would be too long for the shell, and you can use it to keep a set of options in one place.

```text
-O2 -c
square.cpp
-o "my file.o"
```

```sh
v++ @args
```

The file is split at spaces and line breaks, and quotation marks keep a name with spaces together. You can mix `@FILE` with ordinary options.

A related option, `-working-directory=DIR`, makes `v++` read relative paths as if you'd started it in `DIR`.
