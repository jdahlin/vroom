/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.static.cast]/4: a cast to an array type from an operand that cannot initialize it is an error, not only a failed attempt */
struct S {};
using A = int[2];
void f(S s, int *p) {
    (void)static_cast<A>(p);
    (void)(A)(s);
}
template <class T, class U> concept Casts = requires(U u) { static_cast<T>(u); };
static_assert(!Casts<A, S>);
static_assert(Casts<A, int>);
