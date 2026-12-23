/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: a typedef-name aligned as its type is already is no
   other alignment for an expression of the type to carry ([impl.clang]: in a
   packed class either) */
typedef unsigned __int128 Wide __attribute__((aligned(16)));
typedef int Int __attribute__((aligned(4)));
template <class T> T &&declval();
template <class I> struct Reference {
    using type = decltype(*declval<I>());
};
Int from(const Int *p)
{
    return *p;
}
struct __attribute__((packed)) Packed {
    char c;
    decltype(*declval<Int *>() + 0) v;
};
static_assert(sizeof(Packed) == 5);

int main()
{
    const unsigned __int128 wide[2] = {1, 2};
    Wide other = wide[1];
    Reference<const unsigned __int128 *>::type second = wide[1];
    decltype(reinterpret_cast<const Wide *>(wide)[0]) first = wide[0];
    int four = 4;
    decltype(from(&four)) value = from(&four);
    auto deduced = *reinterpret_cast<const Int *>(&four);
    return static_cast<int>(second + first + other) - 5 + value - deduced;
}
