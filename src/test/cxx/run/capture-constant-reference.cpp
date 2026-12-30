/* [basic.def.odr]/4: a reference usable in constant expressions is no odr-
   use, an rvalue reference initialized by a cast neither */
// std: c++20
int x;
int main()
{
    constexpr int &r = x;
    constexpr int &&s = static_cast<int &&>(x);
    auto a = [] { r = 2; };
    a();
    if (x != 2)
        return 1;
    auto b = [] { s = 3; };
    b();
    return x != 3;
}
