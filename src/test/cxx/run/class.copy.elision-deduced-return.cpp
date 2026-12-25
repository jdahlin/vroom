/* cxx-run-flags: -std=c++23 -fsema2 */
/* cxx-run-xfail: TODO.md R24-86, the old analysis deduces an lvalue */
/* [class.copy.elision]/3 (P2266R3): the implicitly movable operand of a return statement is an xvalue,
   also to the deduction of the return type; a captured variable of an enclosing function
   and a structured binding are none */
struct M {
    int v;
    M(int i) : v(i) {}
    M(M &&o) : v(o.v) { o.v = 0; }
    M(const M &o) : v(o.v) {}
};
template <class A, class B> constexpr bool same = __is_same(A, B);

auto &&reference(M &&m) { return m; }
decltype(auto) parenthesized(M &&m) { return (m); }
decltype(auto) named(M &&m) { return m; }
decltype(auto) of_const(const M &&m) { return (m); }
decltype(auto) value(M m) { return m; }
auto &&lvalue(M &m) { return m; }
auto by_value(M &&m) { return m; }
template <class T> decltype(auto) forwarding(T &&t) { return (t); }
auto generic = [](auto &&x) -> auto && { return x; };

struct Two {
    int a, b;
};
Two two;
auto &&bound()
{
    auto &[a, b] = two;
    return a;
}
decltype(auto) bound_parenthesized()
{
    auto &[a, b] = two;
    return (b);
}
static_assert(same<decltype(bound()), int &>);
static_assert(same<decltype(bound_parenthesized()), int &>);

extern M m;
static_assert(same<decltype(reference(M(1))), M &&>);
static_assert(same<decltype(parenthesized(M(1))), M &&>);
static_assert(same<decltype(named(M(1))), M &&>);
static_assert(same<decltype(of_const(M(1))), const M &&>);
static_assert(same<decltype(value(M(1))), M>);
static_assert(same<decltype(lvalue(m)), M &>);
static_assert(same<decltype(by_value(M(1))), M>);
static_assert(same<decltype(forwarding(M(1))), M &&>);
static_assert(same<decltype(forwarding(m)), M &>);
static_assert(same<decltype(generic(M(1))), M &&>);
static_assert(same<decltype(generic(m)), M &>);
M m(7);

int main()
{
    M local(3);
    auto by_reference = [&]() -> auto && { return local; };
    auto by_copy = [local]() -> decltype(auto) { return (local); };
    static_assert(same<decltype(by_reference()), M &>);
    static_assert(same<decltype(by_copy()), const M &>);
    auto copies = [&]() -> M { return local; };
    if (copies().v != 3 || local.v != 3)
        return 1;
    M moved = by_value(static_cast<M &&>(m));
    if (moved.v != 7 || m.v != 0)
        return 2;
    M &&same_object = parenthesized(static_cast<M &&>(local));
    if (&same_object != &local)
        return 3;
    return 0;
}
