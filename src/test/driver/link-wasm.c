/* v++ links a module without a C library (driver/link-wasm.cpp); its other half is link-wasm-twice.c.  It is what
   CPython's build asks of clang for its trampoline.
   Nothing names `note`: `used` keeps it, as Emscripten's EM_JS needs. */
__attribute__((used, section("notes"))) char note[] = "one";
extern int twice(int);
__attribute__((export_name("answer"))) int answer(void)
{
    return twice(21);
}
