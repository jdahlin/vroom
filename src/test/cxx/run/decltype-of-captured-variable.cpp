// [dcl.type.decltype]/1: decltype of a captured variable's name is the
// variable's declared type, not the closure member's (a reference).
template <class T> struct Only;
template <> struct Only<int> { static constexpr int value = 7; };
template <> struct Only<const long> { static constexpr int value = 5; };

int main()
{
    int a = 1;
    const long b = 2;
    auto plain = [&]() {
        a = 3;
        return Only<decltype(a)>::value + Only<decltype(b)>::value;
    };
    auto generic = [&](auto) {
        a = 4;
        return Only<decltype(a)>::value;
    };
    int r = plain() + generic(0);
    return r == 19 ? 0 : 1;
}
