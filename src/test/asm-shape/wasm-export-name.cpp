/* A WebAssembly function's names outside the module, alone in their
 * attribute list, in both syntaxes.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -std=c++20
 * LEVEL: -O2
 * MATCH: f: \.export_name\tf, "ff"
 * MATCH: _Z1gv: \.export_name\t_Z1gv, "gg"
 */
#if !__has_attribute(export_name) || !__has_cpp_attribute(clang::import_name)
#error "clang has these for WebAssembly"
#endif
extern "C" __attribute__((import_module("mm"), import_name("nn"))) int im(int);
extern "C" __attribute__((export_name("ff"))) int f(int x)
{
    return im(x) * 3 + 1;
}
[[clang::export_name("gg")]] int g()
{
    return 3;
}
