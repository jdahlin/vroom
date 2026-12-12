// [ext:clang_ext_vector_type]: a swizzle of several elements (v.xy,
// v.wzyx, v.s31, v.hi, v.lo, v.even, v.odd, v.rg) is a vector of those
// elements in order
typedef float float4 __attribute__((ext_vector_type(4)));
typedef float float2 __attribute__((ext_vector_type(2)));
typedef int int8 __attribute__((ext_vector_type(8)));
typedef int int4 __attribute__((ext_vector_type(4)));

static float4 make(float a, float b, float c, float d)
{
    float4 v;
    v.x = a;
    v.y = b;
    v.z = c;
    v.w = d;
    return v;
}

int main()
{
    float4 v = make(1, 2, 3, 4);
    float2 xy = v.xy;
    if (xy.x != 1 || xy.y != 2)
        return 1;
    float4 r = v.wzyx;
    if (r.x != 4 || r.y != 3 || r.z != 2 || r.w != 1)
        return 2;
    float2 s = v.s31;
    if (s.x != 4 || s.y != 2)
        return 3;
    float2 hi = v.hi, lo = v.lo, even = v.even, odd = v.odd;
    if (hi.x != 3 || hi.y != 4 || lo.x != 1 || lo.y != 2)
        return 4;
    if (even.x != 1 || even.y != 3 || odd.x != 2 || odd.y != 4)
        return 5;
    float2 rg = v.rg;
    if (rg.x != 1 || rg.y != 2)
        return 6;
    int8 w;
    for (int i = 0; i < 8; i++)
        w[i] = i * 10;
    int4 whi = w.hi;
    if (whi.x != 40 || whi.w != 70)
        return 7;
    float4 xxyy = v.xxyy;
    if (xxyy.x != 1 || xxyy.y != 1 || xxyy.z != 2 || xxyy.w != 2)
        return 8;
    return 0;
}
