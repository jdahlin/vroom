//% requires arch=x86_64
//% flags -std=c++23
/* [expr.type.conv]/1 with clang's simple-type-specifier: at the start
   of a statement, in an operand and at namespace scope */
int at_namespace = _BitInt(9)(3);
__typeof__(int) of_typeof = __typeof__(int)(4);
constexpr int braced = _BitInt(5){5};
/* (a width that needs more than 16 bits of the type's representation) */
using Wide = unsigned _BitInt(70777);
static_assert(sizeof(Wide) == 8848);
static_assert(!__is_same(Wide, unsigned _BitInt(5241)));
template <typename T> constexpr int bits = 0;
template <int N> constexpr int bits<unsigned _BitInt(N)> = N;
static_assert(bits<Wide> == 70777 && bits<const Wide *> == 0);
int called;
struct Counts { constexpr Counts(int) {} Counts(long) { called++; } };
int main()
{
    static_assert(_BitInt(13)(42) == 42);
    int x = 1 + _BitInt(13)(5);
    __typeof__(Counts)(1L);
    __typeof__(Counts){2L};
    return (at_namespace + of_typeof + braced + x == 18 && called == 2) ? 0 : 1;
}
