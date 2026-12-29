/* [impl.clang]: a function template named as a builtin overloads it: the
   better match is called (libc++'s copy_move_trivial test) */
int hijacked = 0;
template <class To, class From>
constexpr void *__builtin_memmove(To *to, From *from, decltype(sizeof 0) size)
{
    hijacked++;
    return __builtin_memmove(static_cast<void *>(to),
                             static_cast<const void *>(from), size);
}
struct Item {
    int i;
};
template <class T> void copy(T *to, const T *from, int count)
{
    __builtin_memmove(to, from, count * sizeof(T));
}

int main()
{
    Item from[3]{{1}, {2}, {3}}, to[3]{};
    __builtin_memmove(to, from, sizeof from);
    copy(to + 1, from, 2);
    void *any = to;
    __builtin_memmove(any, from + 2, sizeof(Item));
    if (hijacked != 3)
        return 1;
    return to[0].i * 100 + to[1].i * 10 + to[2].i != 312;
}
