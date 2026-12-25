/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.best]/2.6: a constructor inherited from a constructor template is ambiguous with another, neither more
// constrained nor more specialized than it
extern "C" int printf(const char *, ...);
template <class T> concept Integral = __is_integral(T);
struct Base {
    int which;
    template <class T> requires Integral<T> Base(T, int) : which(1) {}
    template <class T> requires(sizeof(T) >= 4) Base(T, int) : which(2) {}
};
struct Derived : Base { using Base::Base; };
template <class T> constexpr bool made = requires(T t) { Derived(t, 1); };
int main() { printf("%d %d %d %d\n", made<int>, made<char>, Derived('c', 1).which, Derived(1.0, 1).which); }
