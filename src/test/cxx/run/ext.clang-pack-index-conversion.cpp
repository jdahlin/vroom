/* [ext:clang_pack_indexing], [expr.type.conv]: a pack-index-specifier is a
   simple-type-specifier: an element of a pack of types and an initializer,
   also as a template-argument */
template <int N, class T> constexpr int value = N;

template <class... Ts> constexpr int braced()
{
    return value<Ts...[0]{3}, void> + Ts...[1]{4};
}

template <class... Ts> auto called(int n)
{
    return Ts...[sizeof...(Ts) - 1](n);
}

struct Twice {
    int n;
    Twice(int n) : n(2 * n) {}
};

int main()
{
    if (braced<int, short>() != 7)
        return 1;
    if (called<int, Twice>(21).n != 42)
        return 2;
    return 0;
}
