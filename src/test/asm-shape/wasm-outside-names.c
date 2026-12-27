/*
 * What other modules and tools see of a unit: the names of its imports and
 * exports, and main(void) as emcc runs it, by main(argc, argv).
 *
 * Why: without the first the WASI calls of Emscripten's C library are
 * undefined symbols; without the second a program ends before its main.
 *
 * TARGET: wasm32-unknown-emscripten
 * MATCH: shown: \.export_name.shown, "seen"
 * MATCH: before: \.import_module.outside, "host"
 * MATCH: before: \.import_name.outside, "inner"
 * TEXT: main: call.__main_void
 */
__attribute__((import_module("host"), import_name("inner"))) int outside(int);
/* (a name is said before the function that uses it) */
int before(int x)
{
    return x + 1;
}
__attribute__((export_name("seen"))) int shown(int x)
{
    return outside(x);
}
int main(void)
{
    return shown(1);
}
