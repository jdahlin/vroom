// test/vcc/wasm-vector-operators.c as C++, whose vectors are lowered by a front
// end of its own.
/* cxx-run-requires: os=emscripten */
/* cxx-run-flags: -std=c++20 -msimd128 */
#include "../../vcc/wasm-vector-operators.c"
