// [temp.param]/4, [temp.names]/8: type-constraints on a variable template's
// parameters, a pack's too (partition_alloc's free hints)
extern "C" int printf(const char *, ...);
template <typename T> concept small = sizeof(T) <= 4;
template <small T, small... Ts>
inline constexpr int total = (sizeof(T) + ... + sizeof(Ts));
template <typename T> int pick()
{
    if constexpr (requires { total<T>; })
        return total<T>;
    else
        return -1;
}
struct big {
    char bytes[16];
};
int main()
{
    int a = total<char, short, int>;
    int b = pick<short>(), c = pick<big>();
    printf("%d %d %d\n", a, b, c);
    return a != 7 || b != 2 || c != -1;
}
