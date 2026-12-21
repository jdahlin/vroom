/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct]/2: trailing-return-types, of functions, member functions and
// function templates.
typedef int Int;
auto twice(int x) -> Int;
auto twice(int x) -> Int { return 2 * x; }
struct S {
    auto get() const -> const int & { return v; }
    static auto none() -> void {}
    template <class T> auto same(T t) -> T { return t; }
    int v = 3;
};
auto S_make() noexcept -> S { return S(); }
template <class T> auto ident(T t) -> T { return t; }
template <class T> auto pointer(T *t) -> T * { return t; }
int main() {
    S s; int n = 1; S::none();
    return twice(2) + s.get() + s.same(1) + ident(2) + *pointer(&n) + S_make().v - 14;
}
