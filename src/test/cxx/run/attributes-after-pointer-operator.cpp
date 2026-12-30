//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
//% skip when=os:darwin why=ELF section names (Mach-O's are SEGMENT,SECTION)
/* vtest-expect exit=0
   [ext:gnu_attributes]: __attribute__ after a pointer or reference operator is
   of what the declarator declares, not of the pointer type */
extern "C" void *__attribute__((weak)) not_there(unsigned long);
int *__attribute__((weak)) weak_variable;
int *__attribute__((aligned(64))) aligned_variable;
int *__attribute__((section("named"))) in_section;
int *__attribute__((visibility("hidden"))) hidden;
#ifndef _WIN32 /* (the linker's symbol of an ELF section) */
extern int *const __start_named[];
#endif
static int constructed;
int *__attribute__((constructor)) runs_first()
{
    constructed = 7;
    return nullptr;
}
int *__attribute__((noinline)) not_inline() { return &constructed; }
int *__attribute__((always_inline)) inline_() { return &constructed; }
struct S {
    int *__attribute__((aligned(32))) aligned_member;
    char c;
    int *__attribute__((packed)) packed_member;
    void *__attribute__((noinline)) function() { return this; }
};
struct T {
    char c;
    int *__attribute__((packed)) packed_member;
};
int main()
{
    if (not_there != nullptr)
        return 1;
    if (__alignof__(aligned_variable) != 64)
        return 2;
    if (constructed != 7)
        return 3;
    if (alignof(S) != 32 || sizeof(T) != 9)
        return 4;
    if (*not_inline() != 7 || *inline_() != 7)
        return 5;
#ifndef _WIN32
    if (reinterpret_cast<int *const *>(&in_section) != __start_named)
        return 6;
#endif
    S s;
    if (s.function() != &s)
        return 7;
    return 0;
}
