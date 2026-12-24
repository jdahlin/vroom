/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: export-declarations that are well-formed: a redeclaration is
   implicitly exported ([module.interface]/6), an exported const has external
   linkage (its example 5), what names nothing may be exported (P2615R1), and
   a typedef-name of a class with module linkage (its example 3) */
module;
int global();
export module M.sub:part;
export using ::global;
export int f();
int f();
export const int n = 5;
const int k = 6;
export extern const int k_again;
struct S;
export using T = S;
export typedef S U;
export {
    template <class X> concept C = true;
    template <class X> struct A {};
    template <> struct A<int> {};
}
export template <class X> struct A<X *> {};
export template struct A<char>;
export extern "C++" { static int hidden; }
export namespace N { void g(); }
export using namespace N;
export static_assert(sizeof(A<int>) == 1);
export auto closure = [] { return n; };
static_assert(n + k == 11);
/* [module.unit]/7: attached to the global module (clang rejects it) */
void *operator new(decltype(sizeof 0));
