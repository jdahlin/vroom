//% skip when=os:emscripten why=WebAssembly has no instruction cache to clear (clang refuses it)
/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* (libgcc's function) */
/* [ext:gnu_builtins]: __builtin___clear_cache, and the library function of the name declared by hand */
extern "C" void __clear_cache(void *, void *);
int main()
{
    alignas(64) char code[128] = {1};
    __builtin___clear_cache(code, code + 128);
    void (*library)(void *, void *) = __clear_cache;
    library(code, code + 128);
    return code[0] != 1;
}
