// The low lane of a vector read, stored and compared as a scalar while the vector lives on, and
// one vector seen as floats and as integers: a store of the lane leaves what is beside it.
typedef float F __attribute__((vector_size(16)));
typedef double D __attribute__((vector_size(16)));
typedef int I __attribute__((vector_size(16)));

struct Guarded {
    float at[8];
};

__attribute__((noinline)) void store_lane(F v, Guarded *g, I *bits)
{
    g->at[1] = v[0];
    *bits = (I)v;
    g->at[5] = v[0];
}
__attribute__((noinline)) void store_wide(D v, double *p, F *lanes)
{
    p[1] = v[0];
    *lanes = (F)v;
    p[3] = v[0] + v[0];
}
__attribute__((noinline)) int compare(F v, F w, F *p)
{
    *p = v + w;
    if (v[0] < w[0])
        return 1;
    if (v[0] == w[0])
        return 2;
    return 3;
}
__attribute__((noinline)) float arithmetic(F v, F *p, float x)
{
    float r = x * v[0];
    p[0] = p[0] + v;
    r = r - v[0];
    p[1] = p[1] * v;
    return r / v[0];
}
__attribute__((noinline)) I both(F v, F *p, I *q)
{
    I bits = (I)v;
    p[0] = p[0] + v;
    q[0] = q[0] + bits;
    p[1] = p[1] * v;
    return q[0] ^ bits;
}

int main()
{
    Guarded g = {{9, 9, 9, 9, 9, 9, 9, 9}};
    I bits = {};
    store_lane(F{1, 2, 3, 4}, &g, &bits);
    for (int i = 0; i < 8; i++) {
        float want = 9;
        if (i == 1 || i == 5)
            want = 1;
        if (g.at[i] != want)
            return 1 + i;
    }
    if (bits[0] != 0x3f800000 || bits[3] != 0x40800000)
        return 10;
    double d[5] = {7, 7, 7, 7, 7};
    F lanes = {};
    store_wide(D{1, 2}, d, &lanes);
    if (d[0] != 7 || d[1] != 1 || d[2] != 7 || d[3] != 2 || d[4] != 7)
        return 11;
    if (lanes[0] != 0 || lanes[1] != 1.875f || lanes[3] != 2)
        return 12;
    F sum = {};
    if (compare(F{1, 9, 9, 9}, F{2, 0, 0, 0}, &sum) != 1 || sum[0] != 3)
        return 13;
    if (compare(F{2, 0, 9, 9}, F{2, 9, 0, 0}, &sum) != 2 || sum[1] != 9)
        return 14;
    if (compare(F{3, 0, 0, 0}, F{2, 9, 9, 9}, &sum) != 3)
        return 15;
    F p[2] = {{1, 1, 1, 1}, {2, 2, 2, 2}};
    if (arithmetic(F{2, 4, 8, 16}, p, 5) != 4 || p[0][3] != 17 || p[1][2] != 16)
        return 16;
    I q = {1, 2, 3, 4};
    I r = both(F{1, 1, 1, 1}, p, &q);
    if (q[1] != 0x3f800002 || r[1] != 2 || p[0][0] != 4)
        return 17;
    return 0;
}
