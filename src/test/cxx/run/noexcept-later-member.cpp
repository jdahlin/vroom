/* [class.mem]/6: a member function's noexcept-specifier is a complete-class
   context: it names a parameter and a member declared after it. */
struct A {
    void swap(A &o) noexcept(noexcept(helper(o)));
    static void helper(A &) noexcept {}
    void thrower(A &o) noexcept(noexcept(maybe(o))) { maybe(o); }
    static void maybe(A &) {}
};
void A::swap(A &o) noexcept(noexcept(helper(o))) { helper(o); }

int main()
{
    A a, b;
    a.swap(b);
    a.thrower(b);
    static_assert(noexcept(a.swap(b)), "swap is non-throwing");
    static_assert(!noexcept(a.thrower(b)), "thrower may throw");
    return 0;
}
