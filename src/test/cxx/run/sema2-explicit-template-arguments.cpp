/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.arg.explicit] a function template's explicit arguments:
   all of them, the leading ones with the rest deduced (an argument then
   converted to its parameter's type, /6), a non-type one of an
   enumeration, and a template-id called with a dependent explicit
   argument in another template, called at its instantiation; T(u) and
   T() of a type parameter ([expr.type.conv]).  The exit status is the
   number of wrong values */
enum Color { WHITE, BLACK };
template <Color C> int forward() { return C == WHITE ? 8 : -8; }
template <Color C> int twice() { return 2 * forward<C>(); }
template <class T> T zero() { return T(); }
template <class T, class U> T convert(U u) { return T(u); }
template <int N> int times(int x) { return N * x; }
template <class T> T half(T x) { return x / 2; }
int main() {
    int wrong = 0;
    wrong += forward<WHITE>() != 8;
    wrong += forward<BLACK>() != -8;
    wrong += twice<BLACK>() != -16;
    wrong += zero<long>() != 0;
    wrong += convert<int>(3.5) != 3;
    wrong += times<3>(4) != 12;
    wrong += half<int>(7.9) != 3;
    return wrong;
}
