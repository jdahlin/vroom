/*
 * clang's __builtin_wasm_ functions with an effect, of three operands, or
 * whose result no test can print: each is its instruction.
 *
 * Why: a wait or a grow must not be taken for a computation of its operands.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -msimd128 -mrelaxed-simd -matomics -mbulk-memory -mexception-handling
 * WITH: notify: memory\.atomic\.notify
 * WITH: wait: memory\.atomic\.wait32
 * WITH: wait_long: memory\.atomic\.wait64
 * TEXT: grows: memory\.grow(.|\n)*memory\.grow
 * TEXT: sizes: memory\.size(.|\n)*memory\.size
 * TEXT: thread: __tls_size(.|\n)*__tls_align
 * TEXT: throws: throw.__cpp_exception
 * TEXT: jumps: throw.__c_longjmp
 * WITH: madd: f32x4\.relaxed_madd
 * WITH: select: i8x16\.relaxed_laneselect
 * WITH: dot: i32x4\.relaxed_dot_i8x16_i7x16_add_s
 * WITH: swizzle: i8x16\.relaxed_swizzle
 */
typedef float F __attribute__((vector_size(16)));
typedef signed char B __attribute__((vector_size(16)));
typedef int I __attribute__((vector_size(16)));

int notify(int *p, unsigned n)
{
    return (int)__builtin_wasm_memory_atomic_notify(p, n);
}
int wait(int *p, int e, long long t)
{
    return __builtin_wasm_memory_atomic_wait32(p, e, t);
}
int wait_long(long long *p, long long e, long long t)
{
    return __builtin_wasm_memory_atomic_wait64(p, e, t);
}
void grows(void)
{
    __builtin_wasm_memory_grow(0, 1);
    __builtin_wasm_memory_grow(0, 1);
}
__SIZE_TYPE__ sizes(void)
{
    return __builtin_wasm_memory_size(0) + __builtin_wasm_memory_size(0);
}
__SIZE_TYPE__ thread(void)
{
    return __builtin_wasm_tls_size() + __builtin_wasm_tls_align();
}
F madd(F a, F b, F c)
{
    return __builtin_wasm_relaxed_madd_f32x4(a, b, c);
}
B select(B a, B b, B c)
{
    return __builtin_wasm_relaxed_laneselect_i8x16(a, b, c);
}
I dot(B a, B b, I c)
{
    return __builtin_wasm_relaxed_dot_i8x16_i7x16_add_s_i32x4(a, b, c);
}
B swizzle(B a, B b)
{
    return __builtin_wasm_relaxed_swizzle_i8x16(a, b);
}
__attribute__((noreturn)) void throws(void *p)
{
    __builtin_wasm_throw(0, p);
}
__attribute__((noreturn)) void jumps(void *p)
{
    __builtin_wasm_throw(1, p);
}
