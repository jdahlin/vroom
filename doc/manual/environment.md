# Environment variables

A few environment variables change what vroom's programs do. This page lists them, and the ones from GCC and clang that have no effect here.

An option on the command line is usually better, since it's visible in the build's log. Variables help when you can't change the command.

| Variable | What it does | Option that does the same |
| --- | --- | --- |
| [`CPATH`](#directories-for-headers) | directories for headers | `-I` |
| [`C_INCLUDE_PATH`](#directories-for-headers) | the same, for C only | `-isystem` |
| [`CPLUS_INCLUDE_PATH`](#directories-for-headers) | the same, for C++ only | `-isystem` |
| [`SOURCE_DATE_EPOCH`](#date-and-time) | date and time to put in the files | none |
| [`SDKROOT`](#sdk-for-macos) | where the macOS SDK is | `-isysroot` |
| [`INCLUDE`, `LIB`](#visual-studio) | where Visual Studio's headers and libraries are | `-I`, `/libpath:` |

## Directories for headers

`CPATH` has a list of directories, with `:` between them:

```sh
CPATH=$HOME/include:/opt/zlib/include vcc -c main.c
```

`v++` looks there after the directories from `-I`. An empty part in the list means the current directory, so `CPATH=/opt/include:` adds two.

Headers from `C_INCLUDE_PATH` and `CPLUS_INCLUDE_PATH` count as the system's, so they give no warnings. Headers from `CPATH` do. [Directories for headers](options/include-directories.md) has the whole order.

## Date and time

`SOURCE_DATE_EPOCH` is a number of seconds since the start of 1970. `v++` uses it for `__DATE__`, `__TIME__`, and `__TIMESTAMP__`, so building the same source twice gives the same file:

```console
$ cat date.c
const char *built = __DATE__ " " __TIME__;
$ SOURCE_DATE_EPOCH=1700000000 vcc -S date.c -o - | grep asciz
	.asciz	"Nov 14 2023 22:13:20"
```

The time is in UTC. Something that isn't a number is an error:

```console
$ SOURCE_DATE_EPOCH=yesterday vcc -c date.c
vcc: error: environment variable 'SOURCE_DATE_EPOCH' ('yesterday') must be a number
```

`vlink` puts the same time in programs for Windows.

## SDK for macOS

`SDKROOT` is the directory of an SDK, for its headers and libraries:

```sh
SDKROOT=$HOME/MacOSX15.sdk vcc --target=arm64-apple-macos15 -c main.c
```

It has to start with `/`, and applies only when you compile for macOS. `-isysroot` wins over it. [macOS](platforms/macos.md) says where `v++` looks without either.

## Visual Studio

A command prompt from Visual Studio sets `INCLUDE` and `LIB`. `v++` reads `INCLUDE` when it compiles for Windows with Microsoft's libraries, and `vlink` reads `LIB`. Both are lists with `;` between the directories.

Without them, `v++` and `vlink` look for Visual Studio and the Windows SDK in the registry, and then in the directories that `ProgramFiles` and `ProgramFiles(x86)` name.

## Variables without effect

These work with GCC, clang, or their linkers, but `v++` doesn't read them:

| Variable | Use this instead |
| --- | --- |
| `LIBRARY_PATH` | `-L` |
| `LD_RUN_PATH` | `-Wl,-rpath,DIRECTORY` |
| `COMPILER_PATH`, `GCC_EXEC_PREFIX` | not needed: the assembler and linker are part of `v++` |
| `MACOSX_DEPLOYMENT_TARGET` | `-mmacosx-version-min=VERSION` |
| `TMPDIR` | not needed: temporary files go next to the output |
| `NO_COLOR` | `-fno-color-diagnostics` |
| `CCC_OVERRIDE_OPTIONS` | the options themselves |
