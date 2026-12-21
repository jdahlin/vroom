/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: concepts: a concept-id not satisfied in a static_assert, a call
   no constrained candidate accepts ([temp.deduct]/5), a class template's
   constraints not satisfied ([temp.names]/7) and an atomic constraint
   not of type bool ([temp.constr.atomic]/3), clang's words */
template <class T> concept integral = __is_integral(T);
template <class T> concept wrong = sizeof(T);
static_assert(integral<double>);
template <integral T> int f(T) { return 1; }
int x = f(1.0);
template <class T>
    requires integral<T>
struct Box {
    T value;
};
Box<double> box;
static_assert(wrong<int>);
