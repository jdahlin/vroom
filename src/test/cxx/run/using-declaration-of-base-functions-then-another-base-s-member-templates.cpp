/* cxx-run-flags: -std=c++20 */
/* [namespace.udecl]/15, [temp.mem]: a using-declaration of one base's functions
   and then another base's member function templates of the name makes both
   callable (Boost.Cobalt's promise: await_transform from
   promise_cancellation_base, then from enable_await_deferred) */
struct tagc {};
constexpr tagc cancelled;
struct A {
    int f(tagc) { return 1; }
};
struct B {
    template <class T> int f(T *) { return 2; }
};
struct C {
    int f(int) { return 300; }
};
struct P : A, B, C {
    using A::f;
    using B::f;
    using C::f;
};
int main()
{
    P p;
    int x = 0;
    return p.f(cancelled) + p.f(&x) + p.f(7) == 303 ? 0 : 1;
}
