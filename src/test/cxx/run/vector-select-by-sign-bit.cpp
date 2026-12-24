/* cxx-run-xfail: TODO.md R24-86, the old analysis combines the operands' bits by the condition's */
/* [ext:ext_vector_type]: a lane of the condition chooses by its sign bit, whatever its signedness; of a
   GNU vector by being not zero */
#define TYPES(name, lane, count)                                                                   \
    typedef lane name##Ext __attribute__((ext_vector_type(count)));                                \
    typedef lane name##Gnu __attribute__((vector_size(sizeof(lane) * count)));                     \
    __attribute__((noinline)) name##Ext name##_pick(name##Ext m, name##Ext a, name##Ext b)         \
    {                                                                                              \
        return m ? a : b;                                                                          \
    }                                                                                              \
    __attribute__((noinline)) name##Gnu name##_gnu(name##Gnu m, name##Gnu a, name##Gnu b)          \
    {                                                                                              \
        return m ? a : b;                                                                          \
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
        name##Ext r = name##_pick(m, a, b);                                                        \
        name##Gnu g = name##_gnu(gm, ga, gb);                                                      \
        for (int i = 0; i < count; i++)                                                            \
            if (r[i] != (i % 2 ? a[i] : b[i]) || g[i] != (i % 4 ? ga[i] : gb[i]))                  \
                return false;                                                                      \
        return true;                                                                               \
    }
TYPES(U8, unsigned char, 16)
TYPES(I8, signed char, 16)
TYPES(U16, unsigned short, 8)
TYPES(I16, short, 8)
TYPES(U32, unsigned, 4)
TYPES(I32, int, 4)
TYPES(U64, unsigned long long, 2)
TYPES(I64, long long, 2)
TYPES(W32, unsigned, 8)
TYPES(N16, unsigned short, 4)

int main()
{
    if (!U8_right() || !I8_right())
        return 1;
    if (!U16_right() || !I16_right())
        return 2;
    if (!U32_right() || !I32_right())
        return 3;
    if (!U64_right() || !I64_right())
        return 4;
    if (!W32_right() || !N16_right())
        return 5;
    return 0;
}
