# Processors

`v++` generates code for x86-64, arm64, and WebAssembly. The code runs on every processor of the kind you choose, unless you allow newer instructions with an option.

| Topic | On x86-64 | On arm64 | On WebAssembly |
| --- | --- | --- | --- |
| Without options | code for any x86-64 processor | code for any arm64 processor | code for current browsers and Node.js |
| Allow more with | `-march=x86-64-v3`, `-mavx2` | `-march=armv8.1-a` | `-msimd128` |
| Loops use | SSE2, AVX2, or AVX-512 | NEON | 128-bit vectors, with `-msimd128` |
| Intrinsics | `<immintrin.h>` | `<arm_neon.h>`, `<arm_acle.h>` | `<wasm_simd128.h>` |
| Tuned for | Zen 5, and a general setting | nothing in particular | nothing in particular |

x86-64 gets the fastest code. Many [optimization passes](passes.md) run for it alone, and it has had the most measurements.

Each has a page with the details: [x86-64](processors/x86-64.md), [arm64](processors/arm64.md), and [WebAssembly](processors/webassembly.md).

The processor and the system are two separate choices. [Platforms](platforms.md) has the systems.
