/* What WebAssembly's reference to a value of the host's is not: a thing in memory */
//% flags --target=wasm32-unknown-emscripten -std=c++20
struct in_record {
    __externref_t field;
};
__externref_t *pointer;
void variadic(int, ...);
int uses(__externref_t reference)
{
    __externref_t array[3];
    void *address = &reference;
    variadic(1, reference);
    if (reference == reference)
        return sizeof reference;
    return (int)reference;
}
void byref(__externref_t &r);
auto l(__externref_t a) { return [a] { return a; }; }
__externref_t zero() { return {}; }
__externref_t init() { __externref_t x{}; __externref_t y = 0; return __externref_t(); }
auto *n = new __externref_t;
void thr(__externref_t a) { throw a; }
int al = alignof(__externref_t);
