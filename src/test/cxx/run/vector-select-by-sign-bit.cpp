/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-xfail: TODO.md R24-86, the old analysis refuses an ext_vector_type of 3 elements */
/* [ext:ext_vector_type]: a lane of the condition chooses by its sign bit, whatever its signedness; of a
   GNU vector by being not zero */
#define TYPES(name, lane, count)                                                                   \
    typedef lane name##Ext __attribute__((ext_vector_type(count)));                                \
    typedef lane name##Gnu __attribute__((vector_size(sizeof(lane) * count)));                     \
    __attribute__((noinline)) void name##_pick(name##Ext &r, const name##Ext &m, const name##Ext &a, const name##Ext &b)         \
    {                                                                                              \
        r = m ? a : b;                                                                          \
    }                                                                                              \
    __attribute__((noinline)) void name##_gnu(name##Gnu &r, const name##Gnu &m, const name##Gnu &a, const name##Gnu &b)          \
    {                                                                                              \
        r = m ? a : b;                                                                          \
    }                                                                                              \
    static bool name##_right()                                                                     \
    {                                                                                              \
        name##Ext m, a, b;                                                                         \
        name##Gnu gm, ga, gb;                                                                      \
        const lane masks[4] = {0, static_cast<lane>(~0ull), 1,                                     \
                               static_cast<lane>(1ull << (sizeof(lane) * 8 - 1))};                 \
        for (int i = 0; i < count; i++) {                                                          \
            m[i] = gm[i] = masks[i % 4];                                                           \
            a[i] = ga[i] = static_cast<lane>(i + 1);                                               \
            b[i] = gb[i] = static_cast<lane>(i + 60);                                              \
        }                                                                                          \
        name##Ext r; name##_pick(r, m, a, b);                                                        \
        name##Gnu g; name##_gnu(g, gm, ga, gb);                                                      \
        for (int i = 0; i < count; i++)                                                            \
            if (r[i] != (i % 2 ? a[i] : b[i]) || g[i] != (i % 4 ? ga[i] : gb[i]))                  \
                return false;                                                                      \
        return true;                                                                               \
    }
/* (those of no whole register are lane by lane) */
TYPES(U8x2, unsigned char, 2)
TYPES(U8x3, unsigned char, 3)
TYPES(U8x4, unsigned char, 4)
TYPES(U8x5, unsigned char, 5)
TYPES(U8x7, unsigned char, 7)
TYPES(U8x8, unsigned char, 8)
TYPES(U8x16, unsigned char, 16)
TYPES(I8x2, signed char, 2)
TYPES(I8x3, signed char, 3)
TYPES(I8x4, signed char, 4)
TYPES(I8x5, signed char, 5)
TYPES(I8x7, signed char, 7)
TYPES(I8x8, signed char, 8)
TYPES(I8x16, signed char, 16)
TYPES(U16x2, unsigned short, 2)
TYPES(U16x3, unsigned short, 3)
TYPES(U16x4, unsigned short, 4)
TYPES(U16x5, unsigned short, 5)
TYPES(U16x7, unsigned short, 7)
TYPES(U16x8, unsigned short, 8)
TYPES(U16x16, unsigned short, 16)
TYPES(I16x2, short, 2)
TYPES(I16x3, short, 3)
TYPES(I16x4, short, 4)
TYPES(I16x5, short, 5)
TYPES(I16x7, short, 7)
TYPES(I16x8, short, 8)
TYPES(I16x16, short, 16)
TYPES(U32x2, unsigned, 2)
TYPES(U32x3, unsigned, 3)
TYPES(U32x4, unsigned, 4)
TYPES(U32x5, unsigned, 5)
TYPES(U32x7, unsigned, 7)
TYPES(U32x8, unsigned, 8)
TYPES(I32x2, int, 2)
TYPES(I32x3, int, 3)
TYPES(I32x4, int, 4)
TYPES(I32x5, int, 5)
TYPES(I32x7, int, 7)
TYPES(I32x8, int, 8)
TYPES(U64x2, unsigned long long, 2)
TYPES(U64x3, unsigned long long, 3)
TYPES(U64x4, unsigned long long, 4)
TYPES(I64x2, long long, 2)
TYPES(I64x3, long long, 3)
TYPES(I64x4, long long, 4)

int main()
{
    if (!U8x2_right() || !U8x3_right() || !U8x4_right() || !U8x5_right() || !U8x7_right() || !U8x8_right() || !U8x16_right())
        return 1;
    if (!I8x2_right() || !I8x3_right() || !I8x4_right() || !I8x5_right() || !I8x7_right() || !I8x8_right() || !I8x16_right())
        return 2;
    if (!U16x2_right() || !U16x3_right() || !U16x4_right() || !U16x5_right() || !U16x7_right() || !U16x8_right() || !U16x16_right())
        return 3;
    if (!I16x2_right() || !I16x3_right() || !I16x4_right() || !I16x5_right() || !I16x7_right() || !I16x8_right() || !I16x16_right())
        return 4;
    if (!U32x2_right() || !U32x3_right() || !U32x4_right() || !U32x5_right() || !U32x7_right() || !U32x8_right())
        return 5;
    if (!I32x2_right() || !I32x3_right() || !I32x4_right() || !I32x5_right() || !I32x7_right() || !I32x8_right())
        return 6;
    if (!U64x2_right() || !U64x3_right() || !U64x4_right())
        return 7;
    if (!I64x2_right() || !I64x3_right() || !I64x4_right())
        return 8;
    return 0;
}
