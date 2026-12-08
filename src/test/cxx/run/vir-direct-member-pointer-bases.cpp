/* pointers to data members converted between a base and a derived class,
   a null one staying null ([abi:data-member-pointers]) */
struct A {
    int a;
};
struct B {
    int b;
};
struct D : A, B {
    int d;
};
__attribute__((noinline)) int D::*down(int B::*m)
{
    return m;
}
__attribute__((noinline)) int B::*up(int D::*m)
{
    return static_cast<int B::*>(m);
}
int main()
{
    D x;
    x.a = 1;
    x.b = 2;
    x.d = 3;
    int B::*b = &B::b;
    int B::*none = nullptr;
    if (x.*down(b) != 2)
        return 1;
    if (down(none) != nullptr || up(nullptr) != nullptr)
        return 2;
    return x.*up(down(b)) != 2;
}
