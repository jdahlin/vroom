/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.prim.lambda.capture]/3: a simple-capture of a requires-expression's
   parameter, and a concept with a lambda-expression asked for in a template
   whose own parameters are unknown */
template <class F> concept Takes = requires(F f) {
    [f] { return f; }();
    [&f] { return f; }();
    [g = f] { return g; }();
};
template <class T> concept Nested = requires(T t) {
    requires requires(T u) {
        []<class V>(V) { return requires(V v) { [](V) {}(v); }; }(t);
    };
};
template <class> bool never() { return Nested<int>; }
template <class T> bool asked() { return Nested<T> && Takes<T>; }
int main() { return !(Takes<int> && asked<int>()); }
