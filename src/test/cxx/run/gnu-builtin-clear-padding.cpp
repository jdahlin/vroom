/* [ext:clang_builtin_functions] void __builtin_clear_padding(T *) (clang 20;
   T a trivially copyable class): the bytes of the object that no member
   holds are zeroed.  libc++'s atomic compare-exchange of such a class uses
   it where __has_builtin says it exists (answered 0 here). */
typedef __SIZE_TYPE__ size_t;

struct P {
    char c;
    int i;
};

static void clear(P *p)
{
    __builtin_clear_padding(p);
}

/* an object's bits that no value of its type has */
typedef float Three __attribute__((ext_vector_type(3)));
typedef bool Bits __attribute__((ext_vector_type(5)));
struct Unused {
    _BitInt(37) b;
    char c;
    Three v;
    Bits m;
};

static int unused()
{
    Unused x;
    unsigned char *bytes = (unsigned char *)&x;
    int held = 0;
    __builtin_memset(&x, 0xff, sizeof x);
    __builtin_clear_padding(&x);
    for (size_t i = 0; i < sizeof x; i++)
        held += __builtin_popcount(bytes[i]);
    return bytes[4] != 31 || bytes[5] || bytes[8] != 0xff || bytes[9] ||
           bytes[27] != 0xff || bytes[28] || held != 37 + 8 + 96 + 5;
}

/* the bytes of `T` filled with ones that are still set, as a count of bits */
template <class T> static int held()
{
    struct { T value; } x;
    unsigned char *bytes = (unsigned char *)&x;
    int count = 0;
    __builtin_memset(&x, 0xff, sizeof x);
    __builtin_clear_padding(&x);
    for (size_t i = 0; i < sizeof x; i++)
        count += __builtin_popcount(bytes[i]);
    return count;
}

static int types()
{
    int real = 8 * sizeof(long double);
    if (__LDBL_MANT_DIG__ == 64)
        real = 80;
    return held<_BitInt(9)>() != 9 || held<_BitInt(65)>() != 65 ||
           held<long double>() != real ||
           held<_Complex long double>() != 2 * real ||
           held<_Complex float>() != 64;
}

int main()
{
    P p;
    __builtin_memset(&p, 0xff, sizeof p);
    p.c = 1;
    p.i = 2;
    clear(&p);
    unsigned char *bytes = (unsigned char *)&p;
    if (bytes[0] != 1 || bytes[1] != 0 || bytes[2] != 0 || bytes[3] != 0)
        return 2;
    return unused() || types();
}
