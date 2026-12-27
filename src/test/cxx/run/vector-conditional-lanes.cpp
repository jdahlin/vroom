/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: c ? a : b with a vector condition chooses in each
   lane, of an extended vector by the condition's sign bit, of a GNU vector by its being not zero; each
   operand is evaluated once */
#define EXTENDED(name, lane, count) typedef lane name __attribute__((ext_vector_type(count)))
#define GNU(name, lane, count) typedef lane name __attribute__((vector_size(sizeof(lane) * count)))

template <bool Extended, class Mask, class Vector>
__attribute__((noinline)) void pick(Vector &r, const Mask &m, const Vector &a, const Vector &b)
{
    r = m ? a : b;
}

template <bool Extended, class M, class L, class Mask, class Vector> bool chooses(int lanes)
{
    Mask m{};
    Vector a{}, b{};
    /* none, all, the lowest, the sign bit alone, all but the sign bit */
    const M ones = static_cast<M>(~static_cast<M>(0));
    const M sign = static_cast<M>(static_cast<M>(1) << (sizeof(M) * 8 - 1));
    const M masks[5] = {0, ones, 1, sign, static_cast<M>(ones ^ sign)};
    for (int start = 0; start < 5; start++) {
        for (int i = 0; i < lanes; i++) {
            m[i] = masks[(start + i) % 5];
            a[i] = static_cast<L>(i + 1);
            b[i] = static_cast<L>(-i - 60);
        }
        Vector r;
        pick<Extended>(r, m, a, b);
        /* (the result's object an operand's) */
        Vector same = b;
        pick<Extended>(same, m, a, same);
        for (int i = 0; i < lanes; i++) {
            int which = (start + i) % 5;
            bool first = which != 0;
            if (Extended)
                first = which == 1 || which == 3;
            L expected = b[i];
            if (first)
                expected = a[i];
            if (r[i] != expected || same[i] != expected)
                return false;
        }
    }
    return true;
}

/* a condition of M lanes and operands of L lanes, of the same size */
#define CHOOSES(M, L, count)                                                                       \
    {                                                                                              \
        EXTENDED(ExtendedMask, M, count);                                                          \
        EXTENDED(ExtendedVector, L, count);                                                        \
        GNU(GnuMask, M, count);                                                                    \
        GNU(GnuVector, L, count);                                                                  \
        test++;                                                                                    \
        if (!chooses<true, M, L, ExtendedMask, ExtendedVector>(count))                             \
            return test;                                                                           \
        if (!chooses<false, M, L, GnuMask, GnuVector>(count))                                      \
            return 100 + test;                                                                     \
    }
#define COUNTS(M, L, count) CHOOSES(M, L, count) CHOOSES(M, L, count * 2) CHOOSES(M, L, count * 4)

using Schar = signed char;
using Uchar = unsigned char;
using Ushort = unsigned short;
using Long = long long;
using Ulong = unsigned long long;

static int widths()
{
    int test = 0;
    COUNTS(Schar, Schar, 8)
    COUNTS(Uchar, Uchar, 8)
    CHOOSES(Uchar, Schar, 2)
    CHOOSES(Uchar, Uchar, 4)
    COUNTS(short, short, 4)
    COUNTS(Ushort, Ushort, 4)
    CHOOSES(Ushort, short, 2)
    COUNTS(int, int, 2)
    COUNTS(unsigned, unsigned, 2)
    COUNTS(int, float, 2)
    COUNTS(unsigned, float, 2)
    COUNTS(Long, Long, 1)
    COUNTS(Ulong, Ulong, 1)
    COUNTS(Long, double, 1)
    COUNTS(Ulong, double, 1)
    return 0;
}

typedef int Int4 __attribute__((ext_vector_type(4)));
static int order;
static Int4 evaluated(int place, Int4 v)
{
    order = order * 10 + place;
    return v;
}

int main()
{
    if (int wrong = widths())
        return wrong;
    Int4 r = evaluated(1, Int4{-1, 0, -1, 0}) ? evaluated(2, Int4{1, 2, 3, 4}) : evaluated(3, Int4{5, 6, 7, 8});
    if (order != 123 || r[0] != 1 || r[1] != 6 || r[2] != 3 || r[3] != 8)
        return 251;
    return 0;
}
