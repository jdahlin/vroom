// [ext:clang_address_space]: a pointer to a type of an address space
typedef __attribute__((address_space(1))) int one;
template <class T> void t() {}
void w(const __attribute__((address_space(2))) int *, int) {}
void use()
{
    t<one *>();
    t<__attribute__((address_space(1))) int (*)[3]>();
    t<one *__attribute__((address_space(2))) *>();
}
// MANGLE: ??$t@PEAU?$_AS@$00$$BY02$$CAH@__clang@@@@YAXXZ
// MANGLE: ??$t@PEAU?$_AS@$00$$CAH@__clang@@@@YAXXZ
// MANGLE: ??$t@PEAU?$_AS@$01PEAU?$_AS@$00$$CAH@__clang@@@__clang@@@@YAXXZ
// MANGLE: ?w@@YAXPEAU?$_AS@$01$$CBH@__clang@@H@Z
