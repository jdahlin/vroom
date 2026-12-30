/* [ext:clang_convertvector] _Float16 and __int128 lanes to and from a boolean
   vector: a bit per lane that is not zero (-0.0 is) */
/* (WebAssembly has no _Float16; the vectors go by reference: #2136) */
#ifndef __FLT16_MANT_DIG__
int main() {}
#else
typedef bool b4 __attribute__((ext_vector_type(4)));
typedef bool b2 __attribute__((ext_vector_type(2)));
typedef bool b11 __attribute__((ext_vector_type(11)));
typedef __int128 q2 __attribute__((ext_vector_type(2)));
typedef __int128 q11 __attribute__((ext_vector_type(11)));
typedef _Float16 h4 __attribute__((ext_vector_type(4)));
typedef unsigned __int128 uq2 __attribute__((ext_vector_type(2)));
unsigned f1(const q2 &v) { return __builtin_bit_cast(unsigned char, __builtin_convertvector(v, b2)); }
unsigned f2(const h4 &v) { return __builtin_bit_cast(unsigned char, __builtin_convertvector(v, b4)); }
unsigned f3(q11 *v) { return __builtin_bit_cast(unsigned short, __builtin_convertvector(*v, b11)); }
void g1(q2 &to, const b2 &v) { to = __builtin_convertvector(v, q2); }
void g2(h4 &to, const b4 &v) { to = __builtin_convertvector(v, h4); }
bool r(const q2 &v) { return __builtin_reduce_or(__builtin_convertvector(v, b2)); }

int main()
{
    q2 a{static_cast<__int128>(1) << 100, 0};
    h4 h{0.0f, -0.0f, 1.5f, 1e-7f};
    h4 n{__builtin_nanf16(""), 0, 0, 1};
    q11 l{};
    l[0] = 1;
    l[8] = static_cast<__int128>(1) << 64;
    l[10] = -1;
    if ((f1(a) & 3) != 1 || (f1(a.yx) & 3) != 2 || !r(a) || r(q2{}))
        return 1;
    if ((f2(h) & 15) != 0xc || (f2(n) & 15) != 9 || (f3(&l) & 0x7ff) != 0x501)
        return 2;
    q2 g;
    g1(g, b2{true, false});
    if (g[0] != 1 || g[1] != 0)
        return 3;
    h4 k;
    g2(k, b4{true, false, true, true});
    if (k[0] != 1 || k[1] != 0 || k[2] != 1 || k[3] != 1)
        return 4;
    return 0;
}
#endif
