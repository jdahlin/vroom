/* [class.mem]/6: a member function's noexcept-specifier is a complete-class
   context: its constant-expression names a member declared after it. */
struct A {
    void f() noexcept(A::value) {}
    void g() noexcept(!A::value) {}
    static constexpr bool value = true;
};
int main()
{
    A a;
    if (!noexcept(a.f()))
        return 1;
    if (noexcept(a.g()))
        return 2;
    a.f();
    return 0;
}
