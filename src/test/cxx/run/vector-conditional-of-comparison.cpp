/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_vector_size] c ? a : b where c is a comparison, or the logic of such, whose lanes are the mask as they
   are.  Next to conditions that only look like one: the logic of plain integers. */
static int calls;
template <bool Extended, class V> __attribute__((noinline)) const V &seen(const V &v)
{
    calls++;
    return v;
}

#define V(T, N, L) typedef T N __attribute__((vector_size(sizeof(T) * L)))
#define E(T, N, L) typedef T N __attribute__((ext_vector_type(L)))

template <bool Extended, class V, class T, int L> bool right()
{
    V a, b, c, d;
    for (int i = 0; i < L; i++) {
        a[i] = T(i * 3 + 1);
        b[i] = T(10 - i);
        c[i] = T(i + 20);
        d[i] = T(i + 60);
    }
    calls = 0;
    V less = seen<Extended>(a) < seen<Extended>(b) ? seen<Extended>(c) : seen<Extended>(d);
    if (calls != 4)
        return false;
    V minimum = a < b ? a : b;
    V maximum = a < b ? b : a;
    V none = !(a < b) ? c : d;
    V inverted = ~(a < b) ? c : d;
    V both = (a < b) & (a != 4) ? c : d;
    V either = (a >= b) | (a == 1) ? c : d;
    V one = (a >= b) ^ (a == 1) ? c : d;
    for (int i = 0; i < L; i++) {
        T x = a[i], y = b[i], p = c[i], q = d[i];
        bool l = x < y;
        if (less[i] != (l ? p : q) || minimum[i] != (l ? x : y) ||
            maximum[i] != (l ? y : x) || none[i] != (l ? q : p) ||
            inverted[i] != (l ? q : p) || both[i] != (l && x != 4 ? p : q) ||
            either[i] != (!l || x == 1 ? p : q) || one[i] != (!l != (x == 1) ? p : q))
            return false;
    }
    return true;
}

V(signed char, I8, 16);
V(unsigned char, U8, 16);
V(short, I16, 8);
V(unsigned short, U16, 16);
V(int, I32, 4);
V(unsigned, U32, 8);
V(long long, I64, 2);
V(float, F32, 4);
V(double, F64, 4);
V(unsigned char, Small, 4);
E(int, X32, 4);
E(short, X16, 8);
E(signed char, X8, 2);
E(float, XF, 4);

/* (no masks: a lane of a GNU vector chooses by being not zero) */
__attribute__((noinline)) I32 logic(I32 m, I32 n, I32 a, I32 b)
{
    return (m & n) ? a : b;
}
__attribute__((noinline)) I32 inverted(I32 m, I32 a, I32 b)
{
    return ~m ? a : b;
}

int main()
{
    if (!right<false, I8, signed char, 16>() || !right<false, U8, unsigned char, 16>())
        return 1;
    if (!right<false, I16, short, 8>() || !right<false, U16, unsigned short, 16>())
        return 2;
    if (!right<false, I32, int, 4>() || !right<false, U32, unsigned, 8>() || !right<false, I64, long long, 2>())
        return 3;
    if (!right<false, Small, unsigned char, 4>())
        return 4;
    if (!right<true, X32, int, 4>() || !right<true, X16, short, 8>() || !right<true, X8, signed char, 2>())
        return 5;
    F32 f = {1, 5, 3, 0}, g = {2, 4, 3, -1}, h = f < g ? f : g;
    F64 k = {1, 5, 3, 0}, l = {2, 4, 3, -1}, m = k > l ? k : l;
    XF p = {1, 5, 3, 0}, q = {2, 4, 3, -1}, o = p < q ? p : q;
    for (int i = 0; i < 4; i++)
        if (h[i] != (f[i] < g[i] ? f[i] : g[i]) || m[i] != (k[i] > l[i] ? k[i] : l[i]) || o[i] != h[i])
            return 6;
    I32 c = {1, 2, 3, 4}, d = {5, 6, 7, 8}, r = logic(I32{1, 6, 4, -1}, I32{2, 2, 4, 1}, c, d);
    if (r[0] != 5 || r[1] != 2 || r[2] != 3 || r[3] != 4)
        return 7;
    r = inverted(I32{-1, 0, 1, -2}, c, d);
    if (r[0] != 5 || r[1] != 2 || r[2] != 3 || r[3] != 4)
        return 8;
    return 0;
}
