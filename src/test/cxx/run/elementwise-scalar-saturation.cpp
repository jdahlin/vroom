// [ext:clang] __builtin_elementwise_min, _max, _add_sat and _sub_sat on
// scalars of one integer type (libc++'s __saturating_add).
template <class T>
T add(T x, T y) { return __builtin_elementwise_add_sat(x, y); }
template <class T>
T sub(T x, T y) { return __builtin_elementwise_sub_sat(x, y); }

int main()
{
    int bad = 0;
    if (add<signed char>(100, 100) != 127) bad |= 1;
    if (add<signed char>(-100, -100) != -128) bad |= 2;
    if (add<signed char>(5, 6) != 11) bad |= 4;
    if (add<unsigned char>(200, 100) != 255) bad |= 8;
    if (sub<unsigned char>(3, 5) != 0) bad |= 16;
    if (sub<unsigned char>(9, 5) != 4) bad |= 32;
    if (sub<int>(-2147483647 - 1, 1) != -2147483647 - 1) bad |= 64;
    if (sub<int>(2147483647, -5) != 2147483647) bad |= 128;
    if (sub<int>(7, 9) != -2) bad |= 256;
    if (add<long long>(9223372036854775807LL, 1) != 9223372036854775807LL) bad |= 512;
    if (add<unsigned long long>(~0ULL, 1) != ~0ULL) bad |= 1024;
    if (__builtin_elementwise_min(3, -4) != -4) bad |= 2048;
    if (__builtin_elementwise_max(3u, 4u) != 4u) bad |= 4096;
    return bad;
}
