/*
 * wasm-math-builtins.c for C++: with -fno-builtin floor is the program's own
 * and __builtin_floor the instruction still.
 *
 * Why: a C library whose floor is `return __builtin_floor(x);` calls itself.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -std=c++20 -fno-builtin
 * TEXT: floor: f64.floor
 * TEXT: sqrt: f64.sqrt
 * TEXT: ceilf: f32.ceil
 * TEXT: named: call.trunc
 */
extern "C" double floor(double x)
{
    return __builtin_floor(x);
}
extern "C" double sqrt(double x)
{
    return __builtin_sqrt(x);
}
extern "C" float ceilf(float x)
{
    return __builtin_ceilf(x);
}
/* (without the prefix it is the program's own) */
extern "C" double trunc(double x);
extern "C" double named(double x)
{
    return trunc(x);
}
