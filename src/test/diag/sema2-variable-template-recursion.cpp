/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.inst]/16: a variable template specialization whose initializer
   names the next one, without end */
template <int N> constexpr int v = v<N + 1>;
int x = v<0>;
struct A {
    template <class U> friend const class X;
};
