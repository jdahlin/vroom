/* musttail without -mtail-call is unknown in C++ too, and an ordinary call is made */
//% flags --target=wasm32-unknown-emscripten
int callee(int);
int standard(int value) {
    [[clang::musttail]] return callee(value);
}
int gnu(int value) {
    __attribute__((musttail)) return callee(value);
}
template <class T> T both(T value) {
    [[clang::musttail]] return callee(value);
}
template int both(int);
