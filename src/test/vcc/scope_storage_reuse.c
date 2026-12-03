/* Block-scope locals share frame storage once their scopes end (the walker
   frees a block's locals at its end).  Each case keeps an object's address
   escaping (opaque calls) while another object is live, so two live objects
   given the same storage would show up as a wrong value. */
#include <setjmp.h>
#include <string.h>

static void *volatile sink;
__attribute__((noinline)) static void keep(void *p) { sink = p; }
__attribute__((noinline)) static void fill(char *p, int n, char v)
{
    memset(p, v, (unsigned long)n);
}
__attribute__((noinline)) static int sum(const char *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

/* sibling scopes: each object's storage may be the other's, but an outer
   object live across both never is */
static int siblings(int k)
{
    char outer[24];
    fill(outer, 24, 1);
    if (k) {
        char a[40];
        fill(a, 40, 2);
        keep(a);
        if (sum(outer, 24) != 24)
            return 1;
    } else {
        long b[3];
        b[0] = 7;
        keep(b);
    }
    {
        char c[16];
        fill(c, 16, 3);
        keep(c);
        if (sum(outer, 24) != 24 || sum(c, 16) != 48)
            return 2;
    }
    {
        short d[30]; /* bigger than c, smaller than a: a part of a's range */
        fill((char *)d, 60, 4);
        keep(d);
        if (sum(outer, 24) != 24)
            return 3;
    }
    return sum(outer, 24) != 24;
}

/* a nested scope inside a scope whose object is live across it */
static int nested(void)
{
    {
        char a[32];
        keep(a);
    }
    {
        char x[8];
        fill(x, 8, 5);
        keep(x);
        {
            char y[32];
            fill(y, 32, 6);
            keep(y);
            if (sum(x, 8) != 40)
                return 1;
        }
        {
            char z[8];
            fill(z, 8, 7);
            keep(z);
            if (sum(x, 8) != 40)
                return 2;
        }
        return sum(x, 8) != 40;
    }
}

/* a loop re-entering its body scope; the object of one iteration is dead in
   the next, an object declared before the loop is not */
static int loop(void)
{
    char before[16];
    fill(before, 16, 1);
    for (int i = 0; i < 4; i++) {
        char in[16];
        fill(in, 16, (char)(i + 2));
        keep(in);
        if (sum(before, 16) != 16)
            return 1;
        if (i & 1) {
            char odd[64];
            fill(odd, 64, 9);
            keep(odd);
        } else {
            char even[48];
            fill(even, 48, 8);
            keep(even);
        }
        if (sum(in, 16) != 16 * (i + 2))
            return 2;
    }
    return sum(before, 16) != 16;
}

/* goto out of a scope and back into another */
static int jumps(int n)
{
    char keepme[12];
    int r = 0;
    fill(keepme, 12, 1);
    {
        char a[20];
    again:
        fill(a, 20, 2);
        keep(a);
        r += sum(a, 20);
        if (n-- > 0)
            goto out;
    }
    {
        char b[20];
    into:
        fill(b, 20, 3);
        keep(b);
        if (sum(keepme, 12) != 12)
            return 1;
        if (n > 0)
            goto again;
        return r != 80;
    }
out:
    if (sum(keepme, 12) != 12)
        return 2;
    goto into;
}

/* setjmp: a block's storage stays its own */
static jmp_buf env;
__attribute__((noinline)) static void jump(void) { longjmp(env, 1); }
static int with_setjmp(void)
{
    volatile int phase = 0;
    {
        char a[16];
        fill(a, 16, 1);
        keep(a);
        if (setjmp(env)) {
            if (sum(a, 16) != 16)
                return 1;
            return 0;
        }
    }
    {
        char b[16];
        fill(b, 16, 2);
        keep(b);
        phase = 1;
    }
    if (phase)
        jump();
    return 2;
}

/* cleanup variables leave their scope by return, break and goto */
static int cleaned;
static void done(char (*p)[8])
{
    cleaned += sum(*p, 8);
}
static int cleanups(void)
{
    char live[8];
    fill(live, 8, 1);
    for (int i = 0; i < 3; i++) {
        __attribute__((cleanup(done))) char a[8];
        fill(a, 8, 2);
        keep(a);
        if (i == 1)
            break;
        {
            char other[8];
            fill(other, 8, 9);
            keep(other);
        }
    }
    {
        __attribute__((cleanup(done))) char b[8];
        fill(b, 8, 3);
        keep(b);
    }
    return cleaned != 2 * 16 + 24 || sum(live, 8) != 8;
}

int main(void)
{
    if (siblings(1) || siblings(0))
        return 1;
    if (nested())
        return 2;
    if (loop())
        return 3;
    if (jumps(2))
        return 4;
    if (with_setjmp())
        return 5;
    if (cleanups())
        return 6;
    return 0;
}
