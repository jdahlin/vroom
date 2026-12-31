# Build vroom

vroom is built with CMake and Ninja. You need CMake 3.28 or later, Ninja, Python 3, and a compiler that knows C++23, such as clang 23. On Windows, you can use Microsoft's.

Run the commands in the directory `src`:

```sh
cd src
cmake --preset vcc
cmake --build --preset vcc
```

You need the first `cmake` only once. The second builds, and also notices when the build files change. The programs go to `build/linux/src`, or on a Mac to `build/src`.

## Useful commands

| Command | Does |
|---|---|
| `cmake --build --preset vcc -j 8` | Builds with 8 jobs at a time |
| `cmake --build --preset vcc --target vtest` | Builds only one program |
| `cmake --build --preset vcc --target help` | Lists the targets |
| `cmake --build --preset vcc -v` | Shows the commands |
| `cmake --preset vcc --fresh` | Starts over, and forgets your options |
| `cmake --list-presets=all` | Lists the presets |

## Variants

Each preset has its own build directory, so you can keep several:

| Preset | Is |
|---|---|
| `vcc` | The one for daily work |
| `release` | Optimized across files, in `build/release/src`. Use it to compare speed |
| `vcc-asan` | With AddressSanitizer and UndefinedBehaviorSanitizer |
| `vcc-tsan` | With ThreadSanitizer |
| `vcc-gcc` | Built with GCC 15 or later |

In measurements of 2026-12-23, the compiler from `release` needed about a fifth less time for C++ than the one from `vcc`. It takes longer to build, most of all after a small change. You can't make it with Microsoft's compiler.

## Options

Set an option when you configure. It's remembered until you use `--fresh`:

```sh
cmake --preset vcc -DVCC_WERROR=OFF
```

| Option | Default | Does |
|---|---|---|
| `VCC_WERROR` | `ON` | Treats warnings as errors |
| `VCC_EXTRA_WARNINGS` | `ON` | Turns on more warnings than `-Wall -Wextra` |
| `VCC_CCACHE` | `ON` | Uses `ccache` if it's installed |
| `VCC_HOST_CPU` | Depends on the system | Options for the processor that vroom itself runs on |
| `VCC_SANITIZE` | Empty | `address` or `thread` |
| `VCC_LTO` | Empty | An option for link-time optimization, such as `-flto=thin` |
| `VCC_PGO` | Empty | An option for profile-guided optimization |
| `VCC_OUT` | `build/linux/src` | Where the programs go |
| `VCC_LEX_SCALAR` | `OFF` | Uses the lexer without vector instructions |
| `VCC_WIN64` | `OFF` | Builds the runtime library for MinGW |

## Windows

Install Visual Studio or its Build Tools, 2022 or later, with the C++ tools for x64, and also CMake, Ninja, and Python 3. This builds vroom and runs the tests:

```powershell
cd src
cmake --workflow --preset windows
```

It works in any prompt, because the build finds Microsoft's compiler by itself.
