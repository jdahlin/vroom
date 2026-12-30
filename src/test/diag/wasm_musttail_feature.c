/* ... and is known with it */
//% flags --target=wasm32-unknown-emscripten -mtail-call
int callee(int);
int caller(int value) {
    __attribute__((musttail)) return callee(value);
}
