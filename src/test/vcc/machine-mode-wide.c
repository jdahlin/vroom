/* #2215: the complex and wide floating modes, and modes of parameters, of
   pointed-to types and of enumerations. */
typedef _Complex float sc __attribute__((mode(SC)));
typedef _Complex float dc __attribute__((mode(DC)));
typedef float hf __attribute__((mode(HF)));
typedef unsigned char byte __attribute__((mode(byte)));
enum __attribute__((mode(QI))) small { A, B };
_Static_assert(sizeof(sc) == 8 && sizeof(dc) == 16, "complex");
_Static_assert(sizeof(hf) == 2 && sizeof(byte) == 1, "small");
_Static_assert(sizeof(enum small) == 1 && sizeof(A) == 4, "enumeration");
/* (neither Windows nor macOS has a type of 128 bits) */
#if !defined(_WIN32) && !defined(__APPLE__)
typedef _Complex float tc __attribute__((mode(__TC__)));
typedef float tf __attribute__((mode(TF)));
_Static_assert(sizeof(tf) == 16 && sizeof(tc) == 32, "TF and TC");
#endif
#if defined(__x86_64__) && !defined(_WIN32) && !defined(__APPLE__)
typedef float xf __attribute__((mode(XF)));
typedef _Complex float xc __attribute__((mode(XC)));
_Static_assert(__builtin_types_compatible_p(xf, long double), "XF");
_Static_assert(__builtin_types_compatible_p(xc, _Complex long double), "XC");
_Static_assert(__builtin_types_compatible_p(tf, __float128), "TF");
#endif
struct S {
    unsigned __attribute__((mode(DI))) *p;
    int q __attribute__((mode(QI)));
};
_Static_assert(sizeof(struct S) == 2 * sizeof(void *), "a pointer to it");
_Static_assert(sizeof(*((struct S *)0)->p) == 8, "what it points to");

__attribute__((noinline)) static dc twice(dc x) { return x + x; }
__attribute__((noinline)) static long long wide(int x __attribute__((mode(DI))))
{
    return x;
}
int main(void)
{
    dc z = 1.25 + 0x1.0000000000001p0i;
    z = twice(z);
    if (__real__ z != 2.5 || __imag__ z != 0x2.0000000000002p0)
        return 1;
    if (wide(0x123456789abLL) != 0x123456789abLL)
        return 2;
    return 0;
}
