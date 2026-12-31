# WebAssembly instructions

WebAssembly has no processors, but it has grown over the years, and a host may not support its newest parts. This page is about which parts `v++` uses. [WebAssembly](../platforms/webassembly.md) under Platforms says how to compile and link.

## 32-bit and 64-bit

| | `wasm32` | `wasm64` |
| --- | --- | --- |
| Pointers, `size_t`, and `long` | 32 bits | 64 bits |
| Largest memory | 4 GB | more, as far as the host allows |

Both have 64-bit integer instructions, so `long long` is fast in either. Choose `wasm32` unless you need more than 4 GB: pointers take half the space, and more hosts support it.

## Choose a feature set

`-mcpu` takes one of these:

| Name | Features |
| --- | --- |
| `generic` | the default: `bulk-memory`, `multivalue`, `mutable-globals`, `nontrapping-fptoint`, `reference-types`, `sign-ext` |
| `mvp` | none; the first version of WebAssembly |
| `lime1` | `generic` without `bulk-memory` and `reference-types`, and with `extended-const` |
| `bleeding-edge` | everything in the table of features |

## Allow single features

`-mNAME` turns a feature on, and `-mno-NAME` turns it off:

```sh
v++ --target=wasm32-unknown-emscripten -O2 -msimd128 -c filter.cpp
```

| Feature | What it's for |
| --- | --- |
| `simd128` | vectors of 16 bytes, in loops and in `<wasm_simd128.h>` |
| `relaxed-simd` | faster vector instructions whose results can differ slightly between hosts; for intrinsics |
| `fp16` | vectors of 16-bit floating-point numbers |
| `atomics` | atomic instructions, which threads need; `-pthread` turns it on |
| `relaxed-atomics` | atomic instructions with weaker ordering |
| `exception-handling` | C++ exceptions; `-fwasm-exceptions` turns it on |
| `tail-call` | calls that replace the caller, for `[[clang::musttail]]` |
| `bulk-memory`, `bulk-memory-opt` | one instruction to copy or fill memory |
| `nontrapping-fptoint` | converting a number that's too large gives the nearest integer instead of stopping the program |
| `sign-ext` | one instruction to extend a small signed integer |
| `extended-const` | arithmetic in the starting values of globals |
| `multivalue` | functions with several results |
| `wide-arithmetic` | 128-bit addition and multiplication |
| `reference-types`, `gc`, `call-indirect-overlong` | references to objects of the host |
| `mutable-globals`, `multimemory`, `compact-imports` | how modules share globals, memory, and imports |

Some of these only record in the object file that the feature is allowed. With `wide-arithmetic`, for example, `v++` still multiplies in several steps.

The macro for a feature is `__wasm_NAME__`, as in `__wasm_simd128__`. `v++` writes the features into each object file.

## Use `simd128`, or turn off vectorizing

Always give `-msimd128` if your hosts support it, and nearly all do. `v++` vectorizes loops at `-O2` even when it isn't allowed to use vectors. Every vector operation then becomes four or more ordinary ones, which makes the code larger. A file with six small loops gives these sizes:

| Options | Object file |
| --- | --- |
| `-O2` | 3,452 bytes |
| `-O2 -fno-vectorize` | 1,458 bytes |
| `-O2 -msimd128` | 1,677 bytes |

Without `-msimd128`, add [`-fno-vectorize`](../options/vectorize.md). `-Os` doesn't help, since it vectorizes too.

## Limits

- Without `-mtail-call`, `[[clang::musttail]]` gives an ordinary call and no message, so deep recursion can still run out of stack.
- There's no `-mtune`, and no settings for a certain browser or host.
