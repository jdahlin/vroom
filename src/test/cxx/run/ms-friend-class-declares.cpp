/* [ext:microsoft] clang's MS compatibility: `friend class B;` with no prior
   declaration declares B in the innermost enclosing namespace. */
struct A {
    friend class B;
    int x = 3;
};
struct B {
    int f(const A &a) { return a.x; }
};
int main()
{
    A a;
    B b;
    return b.f(a) - 3;
}
