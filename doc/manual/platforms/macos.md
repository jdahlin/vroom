# macOS

`v++` makes programs, dynamic libraries, and bundles for Macs with Apple silicon. You can debug them with `lldb`, and `dsymutil` reads their debug information.

```sh
v++ hello.cpp -o hello
```

The target is `arm64-apple-macos`. There's no support for Macs with Intel processors, or for iOS.

## What you need installed

You need Apple's SDK, which comes with Xcode or with its command-line tools:

```sh
xcode-select --install
```

Everything that isn't vroom's own is in the SDK:

| Part | Comes from |
| --- | --- |
| C and C++ headers | the SDK; the C++ library is `libc++` |
| libraries and frameworks | the SDK lists what's in them, and the system has the code |
| headers such as `<stddef.h>` | vroom |
| startup files | none, since macOS calls `main` itself |
| the linker | vroom |

`v++` looks for the SDK in this order:

1. the directory you give with `-isysroot` or `--sysroot`
2. the one in the environment variable `SDKROOT`
3. `/Library/Developer/CommandLineTools`
4. `/Applications/Xcode.app`
5. the installation that you chose with `xcode-select`

## Dynamic libraries and frameworks

```sh
v++ -dynamiclib square.cpp -install_name @rpath/libsquare.dylib -o libsquare.dylib
v++ main.cpp libsquare.dylib -rpath @executable_path -framework CoreFoundation -o main
```

`-install_name` is where a program looks for the library when it starts. With `@rpath` in it, the program decides, and here that's the program's own directory. [Linking on macOS](../options/macos-linking.md) has the other options.

## Support an older macOS

```sh
v++ -mmacos-version-min=13.0 main.cpp -o main
```

Apple's headers then mark what macOS 13 doesn't have. Give the version with [this option](../options/macos-version.md) and not in the target: `v++` accepts `--target=arm64-apple-macos13`, but ignores the number.

## Compile for macOS on another system

You can make object files without the SDK, as long as the code includes no headers:

```sh
v++ --target=arm64-apple-macos -c square.cpp
```

For headers and linking, `v++` needs a copy of the SDK, which you name with `-isysroot`. Apple's license says where you may use it.

## Limits

- `-dead_strip` is accepted but [removes nothing](https://github.com/jdahlin/vroom/issues/2080).
- `-r`, which combines object files into one, gives an error.
- `CFSTR`, the usual way to write a CoreFoundation string, [doesn't compile](https://github.com/jdahlin/vroom/issues/2079).
- The attribute `ifunc` [gives an error](https://github.com/jdahlin/vroom/issues/2078).
- Every object file says that it was made for [macOS 11.0](https://github.com/jdahlin/vroom/issues/2081), whatever you ask for.
- [`-flto`](../options/link-time-optimization.md) gives a warning and has no effect.
