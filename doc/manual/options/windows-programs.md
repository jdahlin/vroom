# Windows programs: `-mwindows` and `-municode`

These options are for programs built with MinGW, `--target=x86_64-w64-mingw32`, where `v++` compiles C but not C++ yet.

`-mwindows` makes a program without a console window, and `-mconsole` one with it, which is the default. `-municode` starts the program at `wmain` and defines `UNICODE`, so that names such as `CreateWindow` mean the version for wide characters.

```sh
v++ -x c --target=x86_64-w64-mingw32 -municode -mwindows -c main.c
```
