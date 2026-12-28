/* What WebAssembly's reference to a value of the host's is not: a thing in memory */
//% flags --target=wasm32-unknown-emscripten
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
