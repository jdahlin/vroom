/* classes the direct builder passes: empty ones larger than a byte, and ones
   whose whole is one __int128 or long double */
struct Empty {};
struct Matcher : Empty {};
struct Pair_of_empty {
    Empty first;
    Matcher second;
};
struct Many_empty {
    Empty elements[20];
};
struct Int128_holder {
    __int128 v;
};
struct Long_double_holder {
    long double v;
};

long take_empty(long a, Pair_of_empty b, long c, Many_empty d, long e);
Pair_of_empty make_empty(int *count);
long take_wide(long a, Int128_holder b, long c, Long_double_holder d, long e);
Int128_holder make_int128(long v);
Long_double_holder make_long_double(long v);
