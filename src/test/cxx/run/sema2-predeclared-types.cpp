// [impl.clang]: the typedef-names __builtin_va_list and __int128_t, and
// [ext:gnu_float128] __float128.
int format(const char *, __builtin_va_list, __float128 *, __int128_t *,
           __uint128_t *)
{
    return sizeof(__builtin_va_list);
}

int main()
{
    return sizeof(__float128) + sizeof(__int128_t) - 32;
}
