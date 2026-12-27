/* [abi:expressions] sr <unresolved-type>, [impl.clang]: a member alias of the
   class template in a member function's requires-clause, plain or a template,
   is a qualifier level as written when it depends on a template parameter;
   the member of another alias is known, L _Z <encoding> E (WebKit's HashSet) */
template <class T> struct Traits {
    static constexpr bool value = true;
    struct Inner {
        static constexpr bool value = true;
    };
    static constexpr bool call() { return true; }
    using type = Traits;
};
template <class T, class A = Traits<T>> struct Set {
    using Dependent = A;
    using OfParameter = Traits<T>;
    using Known = Traits<int>;
    using Member = typename A::type;
    void a() requires(Dependent::value) {}
    void b() requires(OfParameter::value) {}
    void c() requires(Known::value) {}
    void d() requires(Member::value) {}
    void e() requires(Dependent::Inner::value) {}
    void f() requires(Dependent::call()) {}
    void g() requires(!Dependent::value || Dependent::value) {}
    void h() requires(Known::Inner::value && Known::call() && Known::type::value) {}
    template <class U> void i(U) requires(Known::value) {}
    template <class U> void j(U) requires(Dependent::Inner::value) {}
};
// MANGLE: _ZN3SetIc6TraitsIcEE1aEvQsr9DependentE5value
// MANGLE: _ZN3SetIc6TraitsIcEE1bEvQsr11OfParameterE5value
// MANGLE: _ZN3SetIc6TraitsIcEE1cEvQL_ZNS0_IiE5valueEE
// MANGLE: _ZN3SetIc6TraitsIcEE1dEvQsr6MemberE5value
// MANGLE: _ZN3SetIc6TraitsIcEE1eEvQsr9Dependent5InnerE5value
// MANGLE: _ZN3SetIc6TraitsIcEE1fEvQclsr9DependentE4callE
// MANGLE: _ZN3SetIc6TraitsIcEE1gEvQoontsr9DependentE5valuesr9DependentE5value
// MANGLE: _ZN3SetIc6TraitsIcEE1hEvQaaaaL_ZNS0_IiE5Inner5valueEEclL_ZNS3_4callEvEEL_ZNS3_5valueEE
// MANGLE: _ZN3SetIc6TraitsIcEE1iIiEEvT_QL_ZNS0_IiE5valueEE
// MANGLE: _ZN3SetIc6TraitsIcEE1jIiEEvT_Qsr9Dependent5InnerE5value
void use(Set<char> s)
{
    s.a();
    s.b();
    s.c();
    s.d();
    s.e();
    s.f();
    s.g();
    s.h();
    s.i(1);
    s.j(1);
}
