# Windows programs: `-mwindows` and `-municode`

These options are for programs built with MinGW, `--target=x86_64-w64-mingw32`, where only C works so far. Use `vcc`, which is `v++` for C.

`-mwindows` makes a program without a console window, and `-mconsole` one with it, which is the default. `-municode` starts the program at `wmain` and defines `UNICODE`, so that names such as `CreateWindow` mean the version for wide characters.

```sh
vcc --target=x86_64-w64-mingw32 -municode -mwindows -c main.c
```
