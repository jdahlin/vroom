/*
 * A definition is hidden unless it says otherwise, as clang's driver has it
 * for WebAssembly.
 *
 * Why: a side module would export every function.
 *
 * TARGET: wasm32-unknown-emscripten
 * (a function's text goes on to the next label)
 * MATCH: first: \.hidden.plain
 * MATCH: plain: \.globl.shown
 * NO-MATCH: plain: \.hidden.shown
 */
int first(void)
{
    return 0;
}
int plain(void)
{
    return 1;
}
__attribute__((visibility("default"))) int shown(void)
{
    return 2;
}
