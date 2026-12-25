/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_address_space] what sema2 does not analyse of them */
template <int N> using in = int __attribute__((address_space(N)));
__attribute__((address_space(200))) int far;
struct C { C(); };
__attribute__((address_space(1))) C object;
