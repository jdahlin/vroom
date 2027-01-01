# Building projects with vbuild

`vbuild` takes the place of `ninja`. It reads the same `build.ninja`, so it works with projects set up by CMake, Meson, or GN. The compiler and linker are part of `vbuild` itself, which saves starting a new program for every file.

## Build a project

Configure your project for Ninja with `v++` as the compiler, and name `vbuild` as the program that builds:

```sh
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=v++ -DCMAKE_MAKE_PROGRAM=vbuild
cmake --build build
```

In a directory that's already configured, run `vbuild` where you'd run `ninja`:

```console
$ vbuild
[1/10] Building CXX object CMakeFiles/demo.dir/f8.cpp.o
...
[10/10] Linking CXX executable demo
vbuild: 9 compiles and 1 other commands in 0.8 s, 3.4 s of CPU time; largest process 73 MB
$ vbuild
vbuild: no work to do.
```

`vbuild` always compiles with vroom, even if the project was configured for another compiler. A command that starts with `g++` or `clang++` is read as if it said `v++`. Use `ninja` when you want the other compiler.

## Share headers between files

Most of the time it takes to compile a C++ file goes to its headers, and many files include the same ones. `--share-headers` reads those once and compiles each file from there:

```sh
vbuild --share-headers
```

The more your files have in common, the more it helps. It can also make a build slower: when few files can share, or when the project already has a precompiled header. Time a build with it and one without. These are builds from nothing with six jobs:

| Project | Without | With | Files that shared |
| --- | ---: | ---: | ---: |
| Skia | 43 s | 19 s | 451 of 551 |
| Stockfish 17.1 | 3.2 s | 2.4 s | 18 of 23 |
| vroom | 87 s | 41 s | 1,003 of 1,210 |

A project of a few small files gains nothing.

You don't have to change your code, and each object file is the same as without the option. When `vbuild` can't be sure of that, it compiles the file on its own. The summary at the end of the build says how often that happened and why:

```console
vbuild: headers shared by 451 of 551 compiles, 93 tried and compiled alone
vbuild: not shared because of searched-before (45), altered (18), depends-on (16), included-within (8)
```

Sharing is still an experiment, and it needs Linux. To check it on your project, build once with `--share-headers --verify-shared`. That also compiles every file the ordinary way and compares the two.

## Options

The common options are those of `ninja`:

| Option | Effect |
| --- | --- |
| `-C DIR` | works in `DIR` |
| `-f FILE` | reads `FILE` instead of `build.ninja` |
| `-j N` | runs `N` jobs at a time; the default is the number of processors plus 2 |
| `-k N` | goes on until `N` jobs have failed; 0 means that it never stops |
| `-n` | shows what it would do |
| `-v` | shows the whole commands |
| `-d explain` | says why each file is built |
| `-t TOOL` | runs a tool, such as `clean`, `targets`, or `compdb` |

These are `vbuild`'s own:

| Option | Effect |
| --- | --- |
| `--quiet` | leaves out the summary |
| `-d report=FILE` | writes the time and memory of each job to `FILE` |
| `--share-headers` | reads common headers once |
| `--verify-shared=N%` | checks that share of the files; without a number, all of them |
| `--shared-time-limit=SECONDS` | gives up on sharing for a file that takes longer; the default is 300 |

`-l`, which limits the load on the computer, is accepted but does nothing. If a build makes your computer slow, use a lower `-j`.
