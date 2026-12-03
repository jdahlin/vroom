/* __builtin_vcc_result_address: the hidden result pointer of an in-memory
   result, null in a function without one (clang, which lacks it, fills a
   local the same way) */
#include <stdio.h>
struct big {
    long a[8];
};
__attribute__((noinline)) struct big make(long v)
{
#if __has_builtin(__builtin_vcc_result_address)
    struct big *p = __builtin_vcc_result_address();
#else
    struct big local, *p = &local;
#endif
    for (int i = 0; i < 8; i++)
        p->a[i] = v + i;
    return *p;
}
__attribute__((noinline)) void *none(void)
{
#if __has_builtin(__builtin_vcc_result_address)
    return __builtin_vcc_result_address();
#else
    return 0;
#endif
}
int main(void)
{
    struct big b = make(40);
    printf("%ld %ld %d\n", b.a[0], b.a[7], none() == 0);
    return 0;
}
