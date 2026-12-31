# Another system: `--target`

`--target` compiles for a different system from the one you're on. The same `v++` can do all of them, so there's no separate compiler to install.

```sh
v++ --target=aarch64-linux-gnu -c main.cpp
```

| Target | System |
| --- | --- |
| `x86_64-linux-gnu`, `aarch64-linux-gnu` | Linux |
| `x86_64-linux-musl` | Linux with musl |
| `arm64-apple-macos` | macOS on Apple silicon |
| `x86_64-pc-windows-msvc`, `aarch64-pc-windows-msvc` | Windows |
| `x86_64-w64-mingw32` | Windows with MinGW, C only |
| `wasm32-unknown-unknown`, `wasm64-unknown-unknown` | WebAssembly |

`v++ -dumpmachine` prints the one you get without the option.

To compile more than plain code, you also need the other system's headers and libraries. If `v++` says that a header such as `bits/c++config.h` isn't found, they're missing or incomplete. On Debian and Ubuntu, `g++-aarch64-linux-gnu` installs those for arm64. For other systems, copy them to a directory and name it with [`--sysroot`](sysroot.md).

[Platforms](../platforms.md) has a page for each system, with what works and how to link for it.
