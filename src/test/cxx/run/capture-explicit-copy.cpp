/* [expr.prim.lambda.capture]/15: an entity captured by copy direct-
   initializes its member, so by an explicit constructor too */
// std: c++20
struct A {
    A() = default;
    explicit A(const A &) = default;
    explicit A(A &)
    {
    }
};
int main()
{
    A a;
    auto l = [a] {};
    (void)l;
    return 0;
}
