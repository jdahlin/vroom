/* With -mtail-call a musttail call on WebAssembly is a jump.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -mtail-call
 * LEVEL: -O0 -O2
 * TEXT: _Z6callerii: return_call\t_Z6calleeii
 */
int callee(int, int);
int caller(int a, int b)
{
    [[clang::musttail]] return callee(b, a);
}
