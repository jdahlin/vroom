/* diag-vxx-flags: -std=c++26 */
/* [basic.scope.scope]/5 (P2169): what a placeholder _ may not be, and its
   ambiguous use */
int f();
struct P {
    int a, b;
};
struct M {
    int _;
    int _;
};
void g(int _)
{
    int _ = 1;
}
int main()
{
    int _ = f();
    _ = 2;
    int _ = 3;
    auto [_, x] = P{1, 2};
    {
        int _ = 4;
        _++;
    }
    static int _;
}
void h()
{
    auto [_, _] = P{1, 2};
    [_ = 1, _ = 2] {};
    int _ = 1;
    _++;
}
void i()
{
    static int _;
    int _;
}
void j()
{
    int _;
    static int _;
}
void k(int _, int _);
void l()
{
    int _;
    int _;
    _++;
}
