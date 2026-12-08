/* a pointer to a derived class converted to its virtual base through the
   vbase offset in the virtual table, a null one staying null */
struct V {
    int v = 7;
};
struct A : virtual V {
    int a = 1;
};
struct B : virtual V {
    int b = 2;
};
struct D : A, B {
};
__attribute__((noinline)) V *from_a(A *p)
{
    return p;
}
__attribute__((noinline)) V *from_b(B *p)
{
    return p;
}
int main()
{
    D d;
    A a;
    if (from_a(&d) != from_b(&d) || from_a(&d)->v != 7)
        return 1;
    if (from_a(&a)->v != 7)
        return 2;
    return from_a(nullptr) != nullptr;
}
