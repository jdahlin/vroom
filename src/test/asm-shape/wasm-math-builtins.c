/*
 * __builtin_floor is WebAssembly's instruction, also in the C library's own
 * floor and with -fno-builtin.
 *
 * Why: Emscripten's C library is built with -fno-builtin and defines floor as
 * `return __builtin_floor(x);`: a call there calls itself without end.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -fno-builtin
 * TEXT: floor: f64.floor
 * TEXT: sqrt: f64.sqrt
 * TEXT: ceilf: f32.ceil
 * TEXT: named: call.trunc
 */
double floor(double x)
{
    return __builtin_floor(x);
}
double sqrt(double x)
{
    return __builtin_sqrt(x);
}
float ceilf(float x)
{
    return __builtin_ceilf(x);
}
/* (without the prefix it is the program's own) */
double trunc(double x);
double named(double x)
{
    return trunc(x);
}
