/* cxx-run-flags: -std=c++20 */
/* [class.mem]/6, [basic.lookup.argdep]/3: outside a complete-class context, a member declared later is not found, so it
   does not keep argument-dependent lookup from the free function (Boost.Msm's has_reflect_free); and a member of an
   instantiated class that was declared before is found, in whatever order the instances are made (libstdc++'s
   duration::_S_gcd) */
template <class...> using Void = void;
template <class T> T &&value();
template <class Front> struct Machine {
    template <class State, class = void> struct Reflects {
        static constexpr bool value = false;
    };
    template <class State> struct Reflects<State, Void<decltype(reflect(::value<State &>()))>> {
        static constexpr bool value = true;
    };
    void reflect();
};
struct Plain {
    template <class State> static auto test(int) -> decltype(reflect(value<State &>()), char());
    template <class State> static int test(...);
    void reflect();
};
/* a member declared before, and one a complete-class context finds though it is later */
struct Earlier {
    static long reflect(int);
    template <class State> static auto test(int) -> decltype(reflect(value<State &>()), char());
    template <class State> static int test(...);
    template <class State> static int body(State s) { return later(s); }
    static int later(int i) { return i; }
};
namespace user
{
struct On {
    operator int() const { return 3; }
};
void reflect(On &);
int later(On) { return 0; }
}
template <int N, int D> struct Ratio {
    static constexpr int num = N, den = D;
};
template <class Period> struct Duration {
    static constexpr int gcd(int m, int n) { return n == 0 ? m : gcd(n, m % n); }
    template <class A, class B, int G = gcd(A::num, B::num), int H = gcd(A::den, B::den)>
    using Divide = Ratio<(A::num / G) * (B::den / H), (A::den / H) * (B::num / G)>;
    template <class Other> static constexpr bool harmonic = Divide<Other, Period>::den == 1;
    constexpr Duration() = default;
    template <class Other> requires(harmonic<Other>) constexpr Duration(const Duration<Other> &) {}
};
static_assert(Machine<int>::Reflects<user::On>::value);
static_assert(!Machine<int>::Reflects<int>::value);
static_assert(sizeof(Plain::test<user::On>(0)) == 1);
static_assert(sizeof(Earlier::test<user::On>(0)) == 1);
static_assert(sizeof(Earlier::test<Plain>(0)) == sizeof(int));
static_assert(__is_convertible(Duration<Ratio<1, 1>>, Duration<Ratio<1, 1000>>));
static_assert(!__is_convertible(Duration<Ratio<1, 1000>>, Duration<Ratio<1, 1>>));
int main()
{
    return Earlier::body(user::On()) == 3 ? 0 : 1;
}
