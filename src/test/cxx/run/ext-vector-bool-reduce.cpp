/* C++: the same through the C++ front end */
/* __builtin_reduce_and/or of a vector of bool reads its lanes as bits
   (libc++'s std::mismatch: __all_of of a comparison converted to bool lanes) */
typedef signed char v16 __attribute__((ext_vector_type(16)));
typedef bool b16 __attribute__((ext_vector_type(16)));
typedef bool b8 __attribute__((ext_vector_type(8)));
typedef signed char v8 __attribute__((ext_vector_type(8)));
static __attribute__((noinline)) bool all16(v16 a, v16 b)
{
    return __builtin_reduce_and(__builtin_convertvector(a == b, b16));
}
static __attribute__((noinline)) bool any16(v16 a, v16 b)
{
    return __builtin_reduce_or(__builtin_convertvector(a == b, b16));
}
static __attribute__((noinline)) bool all8(v8 a, v8 b)
{
    return __builtin_reduce_and(__builtin_convertvector(a == b, b8));
}
int main(void)
{
    v16 a = {0}, b = {0};
    v8 c = {0}, d = {0};
    if (!all16(a, b) || !any16(a, b) || !all8(c, d))
        return 1;
    b[3] = 1;
    d[3] = 1;
    if (all16(a, b) || !any16(a, b) || all8(c, d))
        return 2;
    return 0;
}
