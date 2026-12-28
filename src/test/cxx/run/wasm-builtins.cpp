// test/vcc/wasm-builtins.c as C++, and a function of more than four
// diagnose_if attributes, as <wasm_simd128.h>'s constants have.
/* cxx-run-requires: os=emscripten */
/* cxx-run-flags: -std=c++20 -msimd128 -mnontrapping-fptoint */
#include "../../vcc/wasm-builtins.c"

#define CONSTANT(c)                                                            \
    __attribute__((diagnose_if(!__builtin_constant_p(c), "constant", "error")))

static inline int sum(int a, int b, int c, int d, int e, int f) CONSTANT(a)
    CONSTANT(b) CONSTANT(c) CONSTANT(d) CONSTANT(e) CONSTANT(f)
{
    return a + b + c + d + e + f;
}
static_assert(__has_builtin(__builtin_wasm_bitselect));
int six = sum(1, 1, 1, 1, 1, 1);
