/* vectors built directly (-fvir-cxx=only): parameters and results in
   registers, on the stack and by reference, lists, lanes, operators and
   casts */
typedef int I4 __attribute__((__vector_size__(16)));
typedef float F4 __attribute__((__vector_size__(16)));
typedef double D2 __attribute__((__vector_size__(16)));
typedef long long L2 __attribute__((__vector_size__(16)));
typedef short S8 __attribute__((__vector_size__(16)));
typedef char C16 __attribute__((__vector_size__(16)));
typedef int I2 __attribute__((__vector_size__(8)));
typedef int I8 __attribute__((__vector_size__(32)));
typedef float E4 __attribute__((ext_vector_type(4)));

__attribute__((noinline)) I4 add(I4 a, I4 b) { return a + b; }
__attribute__((noinline)) I4 mix(I4 a, I4 b) { return (a * b - a) ^ b; }
__attribute__((noinline)) F4 scale(F4 a, F4 b) { return a * b / b - b; }
__attribute__((noinline)) D2 sum(D2 a, D2 b) { return a + b; }
__attribute__((noinline)) L2 both(L2 a, L2 b) { return (a & b) | (a - b); }
__attribute__((noinline)) S8 shorts(S8 a, S8 b) { return a + b; }
__attribute__((noinline)) C16 chars(C16 a, C16 b) { return a ^ b; }
__attribute__((noinline)) I2 half(int x, I2 a, double d, I2 b)
{
    I2 r = {a[0] + x + b[0], a[1] + (int)d + b[1]};
    return r;
}
__attribute__((noinline)) I8 wide(I8 a, int i)
{
    a[i] += 100;
    return a;
}
__attribute__((noinline)) int many(I4 a, I4 b, I4 c, I4 d, I4 e, I4 f, I4 g,
                                   I4 h, int x, I4 i, I2 j)
{
    return a[0] + b[1] + c[2] + d[3] + e[0] + f[1] + g[2] + h[3] + x + i[1] +
           j[1];
}
__attribute__((noinline)) E4 splat(float x)
{
    E4 r = x;
    return r;
}
__attribute__((noinline)) L2 bits(I4 a) { return (L2)a; }
__attribute__((noinline)) int lane(I4 a, unsigned i) { return add(a, a)[i]; }

struct Held {
    int before;
    I4 v;
};

int main()
{
    I4 a = {1, 2, 3, 4}, b = {5, 6, 7};
    if (b[3] != 0 || add(a, b)[2] != 10 || mix(a, b)[1] != ((12 - 2) ^ 6))
        return 1;
    F4 f = {1, 2, 3, 4};
    if (scale(f, f)[3] != 0)
        return 2;
    D2 d = {1.5, 2.5};
    if (sum(d, d)[1] != 5)
        return 3;
    L2 l = {12, 7}, m = {10, 2};
    if (both(l, m)[0] != ((12 & 10) | 2))
        return 4;
    S8 s = {1, 2, 3, 4, 5, 6, 7, 32767};
    if (shorts(s, s)[6] != 14 || shorts(s, s)[7] != -2)
        return 5;
    C16 c = {1, 2, 3}, e = {3, 3, 3};
    if (chars(c, e)[0] != 2 || chars(c, e)[5] != 0)
        return 6;
    I2 two = {3, 4};
    I2 h = half(1, two, 2.0, two);
    if (h[0] != 7 || h[1] != 10)
        return 7;
    I8 w = {1, 2, 3, 4, 5, 6, 7, 8};
    I8 r = wide(w, 5);
    if (r[5] != 106 || w[5] != 6 || r[7] != 8)
        return 8;
    if (many(a, a, a, a, a, a, a, a, 9, b, two) != 2 * 10 + 9 + 6 + 4)
        return 9;
    if (splat(2.5f)[3] != 2.5f || bits(a)[0] != 0x200000001LL ||
        lane(a, 3) != 8)
        return 10;
    Held held = {1, a};
    held.v = add(held.v, b);
    I4 list[2] = {held.v, a};
    return list[0][0] != 6 || list[1][3] != 4;
}
