/* (v + a - 1) / a * a in a comment */
uint64_t divided(uint64_t v, uint64_t a)
{
    return (v + a - 1) / a * a;
}
uint64_t masked(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}
int64_t negated(int64_t v, uint32_t a)
{
    return (v + a - 1) & -static_cast<int64_t>(a);
}
uint64_t pieces(uint64_t v, uint64_t a)
{
    return (v + a - 1) / a; /* how many, not rounded up */
}
void stored(uint8_t *p, uint64_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = static_cast<uint8_t>(v >> (8 * i));
    for (int i = 0; i < n; i++)
        p[i] =
            static_cast<uint8_t>(v >> 8 * i);
    p[0] = static_cast<uint8_t>(v >> 8);
    bool set = v >> (8 * n) & 1;
}
size_t leb128(uint8_t *p, uint64_t v)
{
    size_t n = 0;
    for (; v > 127; v >>= 7)
        p[n++] = static_cast<uint8_t>(v | 128);
    p[n++] = static_cast<uint8_t>(v);
    v >>= 8;
    return n;
}
