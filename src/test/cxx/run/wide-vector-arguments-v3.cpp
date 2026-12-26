/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* cxx-run-flags: -march=x86-64-v3 */
/* Classes that are one 256-bit vector, and _Atomic vectors, as arguments: behind an ellipsis
   such a class is in memory, by name in a register until the registers run out. */
#include <stdarg.h>

extern "C" int printf(const char *, ...);

typedef float v8 __attribute__((vector_size(32)));
typedef double v4 __attribute__((vector_size(32)));
typedef double v2 __attribute__((vector_size(16)));

union floats { v8 a; float b[8]; };
union doubles { v4 a; double b[4]; };
union one_element { v8 b[1]; };
struct plain { v8 a; };
struct nested { plain a; };
union of_class { plain a; float f; };
union integer { v4 a; int b; };
struct narrow { v2 a; };

template <class T> T made(int from)
{
    T t;
    for (unsigned i = 0; i < sizeof t; i++)
        ((char *)&t)[i] = (char)(from + i);
    return t;
}

template <class T> bool holds(T &t, int from)
{
    for (unsigned i = 0; i < sizeof t; i++)
        if (((char *)&t)[i] != (char)(from + i))
            return false;
    return true;
}

template <class T> __attribute__((noinline)) int listed(int n, ...)
{
    int right = 0;
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        T x = va_arg(ap, T);
        right += holds(x, i);
        right += va_arg(ap, int) == i;
        right += va_arg(ap, double) == i + 0.5;
    }
    va_end(ap);
    return right;
}

template <class T>
__attribute__((noinline)) int named(double e, T a, T b, T c, int k, T d, T f, T g, T h, T i,
                                    double z)
{
    return holds(a, 1) + holds(b, 2) + holds(c, 3) + holds(d, 4) + holds(f, 5) + holds(g, 6) +
           holds(h, 7) + holds(i, 8) + (e == 1) + (k == 9) + (z == 2);
}

template <class T> void check(const char *name)
{
    printf("%s: %d", name,
           listed<T>(3, made<T>(0), 0, 0.5, made<T>(1), 1, 1.5, made<T>(2), 2, 2.5));
    printf(" %d\n", named<T>(1, made<T>(1), made<T>(2), made<T>(3), 9, made<T>(4), made<T>(5),
                             made<T>(6), made<T>(7), made<T>(8), 2));
}

template <class V>
__attribute__((noinline)) int atomics(double e, _Atomic(V) a, _Atomic(V) b, _Atomic(V) c,
                                      _Atomic(V) d, _Atomic(V) f, _Atomic(V) g, _Atomic(V) h,
                                      _Atomic(V) i, double z)
{
    return holds(a, 1) + holds(b, 2) + holds(c, 3) + holds(d, 4) + holds(f, 5) + holds(g, 6) +
           holds(h, 7) + holds(i, 8) + (e == 1) + (z == 2);
}

int main()
{
    check<floats>("floats");
    check<doubles>("doubles");
    check<one_element>("one_element");
    check<plain>("plain");
    check<nested>("nested");
    check<of_class>("of_class");
    check<integer>("integer");
    check<narrow>("narrow");
    printf("atomic: %d %d\n",
           atomics<v4>(1, made<v4>(1), made<v4>(2), made<v4>(3), made<v4>(4), made<v4>(5),
                       made<v4>(6), made<v4>(7), made<v4>(8), 2),
           atomics<v2>(1, made<v2>(1), made<v2>(2), made<v2>(3), made<v2>(4), made<v2>(5),
                       made<v2>(6), made<v2>(7), made<v2>(8), 2));
}
