// [class.dtor]/4: of several prospective destructors the satisfied, most
// constrained one is the class's: libstdc++'s <optional> and <variant> declare
// ~S() = default beside a constrained, user-provided one.
/* cxx-run-flags: -std=c++20 */
template <class T> struct S {
    S() = default;
    S(const S &) = default;
    ~S() = default;
    ~S() requires(!__is_trivially_destructible(T)) {}
};
template <class T> struct R {
    ~R() requires(!__is_trivially_destructible(T)) {}
    ~R() = default;
};
struct M { ~M(){} };
static_assert(__is_trivially_destructible(S<int>) && !__is_trivially_destructible(S<M>));
static_assert(__is_trivially_destructible(R<int>) && !__is_trivially_destructible(R<M>));
static_assert(__is_trivially_copyable(S<int>) && !__is_trivially_copyable(S<M>));
S<int> a; S<M> b; R<int> c; R<M> d;
int main() {}
template <class T> struct Q {
    ~Q() { n = 1; }
    ~Q() requires(sizeof(T) == 1) { n = 2; }
    static inline int n = 0;
};
template <class T> struct N { ~N() requires(sizeof(T) == 1) = default; ~N() requires(sizeof(T) != 1) = delete; };
static_assert(__is_destructible(N<char>) && !__is_destructible(N<int>));
extern "C" int printf(const char *, ...);
int show() { { Q<char> a; Q<int> b; } printf("%d %d\n", Q<char>::n, Q<int>::n); return 0; }
int shown = show();
