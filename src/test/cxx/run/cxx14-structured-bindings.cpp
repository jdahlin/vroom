//% flags -std=c++14 -Wno-c++17-extensions
/* [dcl.struct.bind] before C++17: clang's extension, which libc++'s <map>
   uses in every edition */
struct Two {
    int a, b;
};
template <class T> int sum(T two)
{
    auto [x, y] = two;
    return x + y;
}
int main()
{
    Two two = {1, 2}, all[] = {{3, 4}, {5, 6}};
    auto &[a, b] = two;
    a = 7;
    int total = sum(two) + b;
    for (auto [x, y] : all)
        total += x * y;
    return total - (9 + 2 + 12 + 30);
}
