/* cxx-run-flags: -std=c++20 */
// [temp.inst]/3: the initialization of a static data member of a class
// template "does not occur unless the static data member is itself used in a
// way that requires the definition": not in an unevaluated operand, but where
// its value or the object is.
int runs;
int run() { return ++runs; }
template <class T> struct A {
    static constexpr int bad = T::none;
    static constexpr int size = sizeof(T);
    static constexpr int pair[2] = {3, 4};
    static inline int unused = run();
    static inline int used = run();
};
template <class T, class = void> constexpr bool has = false;
template <class T> constexpr bool has<T, decltype((void)T::bad)> = true;
static_assert(has<A<int>>);
static_assert(sizeof(A<int>::bad) == sizeof(int));
static_assert(noexcept(A<int>::bad));
static_assert(requires { A<int>::bad; });
template <class T> auto named(T) -> decltype(T::bad) { return 0; }
static_assert(sizeof(char[A<short>::size]) == sizeof(short));
static_assert(sizeof(char[A<short>::pair[1]]) == 4);
static_assert(requires { requires A<char>::size == 1; });
int by_default(int a = A<int>::used, int b = A<long>::size) { return a * 100 + b; }
decltype(A<int>::unused) zero = 0;

int main()
{
    return named(A<int>{}) || zero || by_default() != 100 + sizeof(long) ||
           runs != 1;
}
