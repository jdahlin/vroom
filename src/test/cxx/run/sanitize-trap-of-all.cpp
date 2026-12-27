//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
/* cxx-run-flags: -std=c++20 -w -fsanitize=undefined -fsanitize-trap */
/* vtest-expect exit=0
   [ext:clang_array_bounds]: -fsanitize-trap without a list is of every check */
#define main checks
#include "sanitize-array-bounds.cpp"
#undef main

int main()
{
    handle_traps();
    if (!traps(load, 10) || traps(load, 9))
        return 1;
    return 0;
}
