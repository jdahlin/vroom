// [ext:clang_builtin_functions] __sync_fetch_and_min, _max, _umin and _umax:
// the value before comes back, the smaller or larger (signed or unsigned
// by the builtin) is stored.  (clang's forms take int and unsigned int.)
int main()
{
    int i = 5;
    if (__sync_fetch_and_min(&i, -2) != 5 || i != -2)
        return 1;
    if (__sync_fetch_and_min(&i, 3) != -2 || i != -2)
        return 2;
    if (__sync_fetch_and_max(&i, 9) != -2 || i != 9)
        return 3;
    if (__sync_fetch_and_max(&i, 1) != 9 || i != 9)
        return 4;
    unsigned u = 7;
    if (__sync_fetch_and_umax(&u, 0xfffffff0u) != 7 || u != 0xfffffff0u)
        return 5;
    if (__sync_fetch_and_umin(&u, 4u) != 0xfffffff0u || u != 4u)
        return 6;
    return 0;
}
