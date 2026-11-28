// std: c++20
/* clang's __builtin_memmove and __builtin_memcpy are constant expressions
   on the elements of arrays of one scalar type (libc++'s
   __constexpr_memmove, std::char_traits<char>::copy): the bytes are a whole
   number of elements, overlapping ranges are copied as memmove does */
constexpr bool copies()
{
    char a[8] = {};
    __builtin_memcpy(a, "abc", 4);
    int b[4] = {1, 2, 3, 4};
    int c[4] = {};
    __builtin_memmove(c, b, sizeof b);
    return a[0] == 'a' && a[2] == 'c' && a[3] == 0 && c[3] == 4;
}
static_assert(copies());
constexpr bool overlaps()
{
    int a[6] = {1, 2, 3, 4, 5, 6};
    __builtin_memmove(a + 2, a, 3 * sizeof(int));
    bool forward = a[2] == 1 && a[3] == 2 && a[4] == 3 && a[5] == 6;
    int b[6] = {1, 2, 3, 4, 5, 6};
    __builtin_memmove(b, b + 2, 3 * sizeof(int));
    return forward && b[0] == 3 && b[1] == 4 && b[2] == 5 && b[3] == 4;
}
static_assert(overlaps());
constexpr bool result_is_destination()
{
    char a[4] = {};
    const void *p = __builtin_memcpy(a, "xyz", 3);
    return p == a && a[1] == 'y';
}
static_assert(result_is_destination());
int main()
{
    return 0;
}
