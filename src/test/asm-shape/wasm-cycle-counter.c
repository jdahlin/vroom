/*
 * __builtin_readcyclecounter is 0, as clang's: WebAssembly has no counter.
 *
 * Why: it was arm64's instruction, which the assembler refused.
 *
 * TARGET: wasm32-unknown-emscripten
 * TEXT: counter: i64.const.0
 */
unsigned long long counter(void)
{
    return __builtin_readcyclecounter();
}
