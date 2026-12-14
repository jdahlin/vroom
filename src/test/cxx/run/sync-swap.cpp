// [ext:clang_builtin_functions] __sync_swap and its sized forms: the old
// value comes back, the new one is stored.
int main()
{
    int i = 5;
    if (__sync_swap(&i, 9) != 5 || i != 9)
        return 1;
    signed char c = -3;
    if (__sync_swap(&c, 7) != -3 || c != 7)
        return 2;
    long long l = 1LL << 40;
    if (__sync_swap(&l, 2LL) != (1LL << 40) || l != 2)
        return 3;
    unsigned short s = 65535;
    if (__sync_swap_2(&s, 1) != 65535 || s != 1)
        return 4;
    return 0;
}
