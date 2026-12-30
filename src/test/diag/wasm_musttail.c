/* WebAssembly has tail calls with -mtail-call alone: musttail is unknown without it */
//% flags --target=wasm32-unknown-emscripten
int callee(int);
int caller(int value) {
    __attribute__((musttail)) return callee(value);
}
