/* cxx-run-flags: -fsema2 */
/* [expr.prim.fold]/1: .* and ->* as fold-operators; [expr.prim.req.compound]:
   a concept whose default argument names the constrained type; [expr.new]/8:
   a bound is not manifestly constant-evaluated */
extern "C" int printf(const char *, ...);

struct A {
    struct B {
        struct C {
            int d;
        } c;
    } b;
} a{{{7}}};

template <typename T, typename... Ts>
constexpr decltype(auto) apply(T &t, Ts... ts)
{
    return (t.*....*ts);
}
template <typename T, typename... Ts>
constexpr auto signature(T t, Ts... ts) -> decltype((t->*...->*ts))
{
    return (t->*...->*ts);
}
static_assert(&apply(a, &A::b, &A::B::c, &A::B::C::d) == &a.b.c.d);

template <class T, class U = typename T::type>
concept same_size = sizeof(T) == sizeof(U);
template <class T>
    requires requires { { T() } -> same_size; }
constexpr int chosen(T)
{
    return 1;
}
constexpr int chosen(...)
{
    return 2;
}
struct with_type {
    using type = int;
    int value;
};
struct other_size {
    using type = char;
    int value;
};

/* [impl.clang]: a concept's default arguments are in no mangled name */
template <class T, class V, class U = int>
concept three = sizeof(T) == sizeof(U);
template <class T> three<char> auto placeholder(T t)
{
    return t.value;
}
template <three<long> T> int constrained(T)
{
    return 5;
}
template <class T, class U = int> constexpr int variable = sizeof(U);
template <int> struct number_of {
};
template <class T> number_of<variable<T>> in_type(T)
{
    return {};
}

consteval int in_constant()
{
    return __builtin_is_constant_evaluated();
}

int main()
{
    apply(a, &A::b, &A::B::c, &A::B::C::d) = 9;
    signature(&a, &A::b).c.d++;
    int *run_time = new int[__builtin_is_constant_evaluated() ? 1 : 3]{1, 2, 3};
    printf("%d %d %d %d %d %d\n", a.b.c.d, chosen(with_type()),
           chosen(other_size()), chosen(3), in_constant(), run_time[2]);
    delete[] run_time;
    in_type(1);
    printf("%d %d\n", placeholder(with_type{6}), constrained(1));
}
