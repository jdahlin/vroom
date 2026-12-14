// [ext:clang_atomic] __atomic_fetch_min/max and __atomic_min/max_fetch of
// bytes and halfwords, signed and unsigned: the value before or after.
int main()
{
    signed char c = -5;
    if (__atomic_fetch_max(&c, 3, __ATOMIC_SEQ_CST) != -5 || c != 3)
        return 1;
    if (__atomic_fetch_min(&c, -7, __ATOMIC_SEQ_CST) != 3 || c != -7)
        return 2;
    unsigned char u = 200;
    if (__atomic_fetch_max(&u, 100, __ATOMIC_SEQ_CST) != 200 || u != 200)
        return 3;
    if (__atomic_min_fetch(&u, 100, __ATOMIC_SEQ_CST) != 100 || u != 100)
        return 4;
    short s = -300;
    if (__atomic_max_fetch(&s, -400, __ATOMIC_SEQ_CST) != -300 || s != -300)
        return 5;
    unsigned short h = 65000;
    if (__atomic_min_fetch(&h, 7, __ATOMIC_SEQ_CST) != 7 || h != 7)
        return 6;
    return 0;
}
