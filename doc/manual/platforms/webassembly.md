# WebAssembly

`v++` compiles C and C++ to WebAssembly, for browsers, Node.js, and other hosts. You can use it alone for a few functions, or behind [Emscripten](https://emscripten.org) for whole programs.

| Target | Use |
| --- | --- |
| `wasm32-unknown-unknown`, `wasm64-unknown-unknown` | functions, with no C library |
| `wasm32-unknown-emscripten`, `wasm64-unknown-emscripten` | programs, through Emscripten |

`wasm32` has 32-bit pointers and can use 4 GB of memory. `wasm64` has 64-bit pointers, and needs a host that supports them.

## A few functions, without a C library

```cpp
extern "C" int add(int a, int b) { return a + b; }
```

```sh
v++ --target=wasm32-unknown-unknown -O2 -nostdlib -Wl,--no-entry -Wl,--export=add add.cpp -o add.wasm
```

`--no-entry` says that there's no `main`, and `--export` makes a function visible to the host. The file is about 230 bytes. This script calls it in Node.js:

```js
const bytes = require("fs").readFileSync("add.wasm");
WebAssembly.instantiate(bytes).then(m => console.log(m.instance.exports.add(2, 3)));
```

You can also say it in the source, and call functions that the host provides:

```c
__attribute__((import_module("env"), import_name("now"))) int now(void);
__attribute__((export_name("next"))) int next(void) { return now() + 1; }
```

The host passes `now` to `WebAssembly.instantiate` in the object `{ env: { now: ... } }`.

## Whole programs

This doesn't work at the moment without a workaround. `v++` rejects the option `-iwithsysroot`, which Emscripten always uses, and you get `unknown argument: '-iwithsysroot/include/compat'`. It also warns that `-ffile-prefix-map` isn't implemented, and Emscripten builds its libraries with `-Werror`. Until that's fixed, `clang` and `clang++` in the following steps have to be scripts instead of links. They run `vcc` and `v++`, leave out `-ffile-prefix-map`, and replace `-iwithsysroot/DIR` with `-isystem` and `DIR` in Emscripten's cache.

Emscripten brings the C and C++ libraries, and the JavaScript that starts the program. It normally runs clang and `wasm-ld`. To make it run vroom, give it a directory where those names lead to vroom:

```sh
mkdir tools
ln -s "$EMSDK"/upstream/bin/llvm-* tools/
ln -s "$(which vcc)" tools/clang
ln -s "$(which v++)" tools/clang++
ln -s "$(which vlink)" tools/wasm-ld
```

Then write a file `config` that names the directory, with full paths:

```python
LLVM_ROOT = '/home/ada/tools'
BINARYEN_ROOT = '/home/ada/emsdk/upstream'
NODE_JS = '/usr/bin/node'
CACHE = '/home/ada/cache'
```

`CACHE` is where Emscripten puts the libraries, which it now compiles with `v++` the first time you need them.

```sh
export EM_CONFIG=$PWD/config
em++ -Wno-version-check -fwasm-exceptions hello.cpp -o hello.js
node hello.js
```

Programs with iostreams, exceptions, and threads run in Node.js, and so does 64-bit code with `-m64`.

## Exceptions and `longjmp`

Use `-fwasm-exceptions`. Without it, a `catch` never runs: Emscripten stops the program at the first exception. The older kind, `-fexceptions`, goes through JavaScript and gives an error.

For `setjmp` and `longjmp`, add `-sSUPPORT_LONGJMP=wasm` as well.

## Vector instructions

With `-msimd128`, loops use WebAssembly's vector instructions, and you can call them through `<wasm_simd128.h>`:

```c
#include <wasm_simd128.h>
v128_t sum(v128_t a, v128_t b) { return wasm_i32x4_add(a, b); }
```

## Options only for WebAssembly

| Option | Effect |
| --- | --- |
| `-fwasm-exceptions` | uses WebAssembly's own exceptions |
| `-msimd128` | uses vector instructions |
| [`-mexec-model=reactor`](../options/wasm-exec-model.md) | makes a library with a start function instead of a program |
| `-Wl,--no-entry` | the module has no `main` |
| `-Wl,--export=NAME`, `-Wl,--export-all` | make one function, or all, visible to the host |
| `-Wl,--allow-undefined` | takes missing functions from the host |
| `-Wl,--import-memory` | uses memory that the host made |
| `-Wl,--initial-memory=SIZE`, `-Wl,--max-memory=SIZE` | set the size of the memory |

## Limits

- [WASI](https://github.com/jdahlin/vroom/issues/2123) isn't supported as a system. `--target=wasm32-wasip1` compiles, but nobody has tested a program for it.
- `vlink` can't make modules that are loaded while the program runs.
- From `-O1`, a debugger can't show [local variables](https://github.com/jdahlin/vroom/issues/2086).
- [`-flto`](../options/link-time-optimization.md) gives a warning and has no effect.
