/* asm goto through VIR (arm64): inputs, several labels, a label also
   reached by other code, values live into the labels, in a loop, and
   outputs on the fallthrough and the label paths. */
#include <stdio.h>

#define NI __attribute__((noinline))

#if defined(__aarch64__)
NI int one(int x)
{
    __asm__ goto("cbnz %w0, %l[yes]" : : "r"(x) : : yes);
    return 1;
yes:
    return 2;
}
NI int three_way(long x)
{
    __asm__ goto("cmp %0, #1\n\tb.eq %l1\n\tcmp %0, #2\n\tb.eq %l2"
                 : : "r"(x) : "cc" : l1, l2);
    return 0;
l1:
    return 10;
l2:
    return 20;
}
NI long live_across(long a, long b, long c, int take)
{
    long s = a * 3 + b;
    __asm__ goto("cbnz %w0, %l[out]" : : "r"(take) : "x9", "x10" : out);
    s += c;
    return s;
out:
    return s * 2 + c;
}
NI long shared_label(long n)
{
    long s = 0;
    if (n > 100)
        goto done;
    for (long i = 0; i < n; i++) {
        s += i;
        __asm__ goto("cmp %0, #50\n\tb.gt %l[done]" : : "r"(s) : "cc" : done);
    }
    s += 1000;
done:
    return s;
}
NI int named_label(int x)
{
    __asm__ goto("cbz %w[v], %l[zero]" : : [v] "r"(x) : : zero);
    return x;
zero:
    return -1;
}
NI long memory_output(long *p, int take)
{
    __asm__ goto("str %1, %0\n\tcbnz %w2, %l3" : "=m"(*p) : "r"(7L), "r"(take) : : skip);
    return *p;
skip:
    return *p + 100;
}
NI long with_outputs(long x)
{
    long r;
    __asm__ goto("add %0, %1, #1\n\tcmp %1, #5\n\tb.gt %l[big]"
                 : "=r"(r) : "r"(x) : "cc" : big);
    return r;
big:
    return r * 10;
}
NI long two_outputs(long x, long y)
{
    long a, b;
    __asm__ goto("add %0, %2, %3\n\tsub %1, %2, %3\n\tcbz %2, %l[zero]"
                 : "=r"(a), "=r"(b) : "r"(x), "r"(y) : : zero);
    return a * 100 + b;
zero:
    return a + b * 1000;
}
NI long inout_goto(long x)
{
    __asm__ goto("add %0, %0, #3\n\tcmp %0, #10\n\tb.ge %l[ge]"
                 : "+r"(x) : : "cc" : ge);
    return x;
ge:
    return -x;
}
#endif

int main(void)
{
#if defined(__aarch64__)
    long m = 0;
    printf("%d %d\n", one(0), one(5));
    printf("%d %d %d\n", three_way(0), three_way(1), three_way(2));
    printf("%ld %ld\n", live_across(1, 2, 3, 0), live_across(1, 2, 3, 1));
    printf("%ld %ld %ld\n", shared_label(5), shared_label(20), shared_label(200));
    printf("%d %d\n", named_label(0), named_label(4));
    printf("%ld %ld\n", memory_output(&m, 0), memory_output(&m, 1));
    printf("%ld %ld\n", with_outputs(2), with_outputs(9));
    printf("%ld %ld\n", two_outputs(5, 3), two_outputs(0, 3));
    printf("%ld %ld\n", inout_goto(1), inout_goto(8));
#endif
    return 0;
}
