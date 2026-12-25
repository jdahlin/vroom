/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct]/18: auto invents a template parameter in the parameters of the
   function alone, not in those of the function type it returns */
void (*f(auto x))(auto y) { return nullptr; }
void (*g(auto x, auto y))(auto z) { return nullptr; }
template <class T> void (*h(T, auto x))(auto y) { return nullptr; }
struct S {
    void (*m(auto x))(auto y);
};
auto l = [](auto x, void (*p)(auto)) {};
void (*ok(auto x))(int) { return nullptr; }
void (*after)(int) = ok(1);
