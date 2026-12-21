/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: attributes that change a layout, a type, a symbol or a mangled
   name, refused until their rule is written */
struct A {
    [[no_unique_address]] int m;                  /* [dcl.attr.nouniqueaddr] */
};
alignas(16) int b;                                /* [dcl.align] */
int c __attribute__((aligned(16)));               /* [ext:gnu_attributes] */
typedef int d __attribute__((mode(DI)));
__attribute__((visibility("hidden"))) int e;
__attribute__((abi_tag("x"))) int f();            /* [abi:mangle.abi-tag] */
__attribute__((weak)) int g;
