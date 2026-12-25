/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.over.link]/6, [temp.variadic]/7, [expr.prim.lambda.closure]/7: what
   is ill-formed of constraints, and what is declared without them */
template <class T> concept C = sizeof(T) > 0;
template <class T, class U> concept D = true;
template <class T> concept Pointer = requires(T t) { *t; };

/* a function whose trailing requires-clause is in error is declared */
template <class T> void dropped() requires nosuch<T>;
void calls() { dropped<int>(); }

/* the constraints of a redeclaration */
template <C T> struct A;
template <Pointer T> struct A;
template <class T> requires C<T> struct A;
template <class T> struct B;
template <class T> requires C<T> struct B;
template <Pointer T> struct F {
    template <C U> friend struct F;
};
F<int *> f;

/* packs */
template <class... T> void packs(T... t) {
    ([]<class... U, D<U> V>(V) {}(0), ...);
    ([]<class... U>() -> D<U> auto { return 1; }(), ...);
    (requires(T... u) { u + 1; } && ...);
}
template <class... T> auto trailing() -> D<T> auto { return 1; }

/* a member alias template of a specialization */
template <int N> struct Sized {
    template <class U> requires(sizeof(U) == N) using type = U;
};
Sized<4>::type<int> four;
Sized<5>::type<int> five;

/* a closure type whose operator() has unsatisfied constraints */
template <bool N> void converts() {
    auto l = []() requires N {};
    void (*p)() = l;
}
template void converts<true>();
template void converts<false>();

/* decltype(auto) of nothing */
Pointer decltype(auto) nothing() { return; }

/* a concept in error constrains nothing */
template <class T> concept Invalid = nosuch;
template <Invalid T> void unconstrained(T);
void uses() { unconstrained(1); unconstrained(); }

/* a name that is no concept in the namespace named */
namespace N { template <class T> concept E = true; }
namespace M {
void names() {
    N::template E<int>;
    M::template E<int>;
}
}
