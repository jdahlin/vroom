/* [ext:clang_shufflevector], [ext:clang_convertvector] and a cast of a
   vector to a scalar of its size ([ext:gnu_vector_size]) */
/* cxx-run-vflags: -fvir-cxx=only */
typedef int v4i __attribute__((vector_size(16)));
typedef float v4f __attribute__((vector_size(16)));
typedef int v2i __attribute__((vector_size(8)));

__attribute__((noinline)) v4i interleave(v4i a, v4i b)
{
    return __builtin_shufflevector(a, b, 0, 4, 1, 5);
}
__attribute__((noinline)) v4i reverse(v4i a)
{
    a = __builtin_shufflevector(a, a, 3, 2, 1, 0);
    return a;
}
__attribute__((noinline)) v4f to_float(v4i a)
{
    return __builtin_convertvector(a, v4f);
}
__attribute__((noinline)) v4i to_int(v4f a)
{
    return __builtin_convertvector(a, v4i);
}
__attribute__((noinline)) long long bits(v2i a)
{
    return (long long)a;
}

int main()
{
    v4i a = {1, 2, 3, 4}, b = {5, 6, 7, 8};
    v4i m = interleave(a, b);
    if (m[0] != 1 || m[1] != 5 || m[2] != 2 || m[3] != 6)
        return 1;
    v4i r = reverse(a);
    if (r[0] != 4 || r[3] != 1)
        return 2;
    v4f f = to_float(a);
    if (f[2] != 3.0f)
        return 3;
    f[2] = -7.75f;
    if (to_int(f)[2] != -7)
        return 4;
    v2i c = {1, 2};
    if (bits(c) != 0x200000001LL)
        return 5;
    return 0;
}
