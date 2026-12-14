/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Loops with a small constant trip count that leave early (fully unrolled at -O2): a search
   returning what it found, two early exits, the found entry's fields read after a branch in
   the exit's code, the counter after the normal exit, and a selection loop that if-conversion
   makes straight-line (unrolled after it). */
int printf(const char *, ...);

struct entry {
    unsigned short key;
    unsigned char depth, age;
    short value;
};

__attribute__((noinline)) static int find(const struct entry *e, unsigned short key)
{
    for (int i = 0; i < 3; i++)
        if (e[i].key == key)
            return i * 1000 + e[i].value;
    return -1;
}

/* the exit's code branches and joins again before it reads the entry: stays a loop (the join
   is not the exit's alone), still right */
__attribute__((noinline)) static int find_deep(const struct entry *e, unsigned short key,
                                               int flag)
{
    int r = 0;
    for (int i = 0; i < 4; i++) {
        const struct entry *p = &e[i % 3];
        if (p->key == key) {
            if (flag)
                r = p->depth;
            else
                r = p->age + i;
            return r + 7 * i;
        }
    }
    return -2;
}

/* two ways out of the body */
__attribute__((noinline)) static int two_exits(const int *a, int lo, int hi)
{
    int i;
    for (i = 0; i < 5; i++) {
        if (a[i] < lo)
            return -100 - i;
        if (a[i] > hi)
            return 100 + i + a[i];
    }
    return i;
}

/* the counter and a carried value after a loop that may leave early */
__attribute__((noinline)) static int after(const int *a)
{
    int i, s = 0;
    for (i = 0; i < 4; i++) {
        s += a[i];
        if (s > 50)
            return s * 10 + i;
    }
    return s + i;
}

/* the entry to replace: a branch that if-conversion makes a select */
__attribute__((noinline)) static const struct entry *replace(const struct entry *e,
                                                             unsigned char gen)
{
    const struct entry *r = e;
    for (int i = 1; i < 3; i++)
        if (r->depth - ((263 + gen - r->age) & 0xf8) * 2 >
            e[i].depth - ((263 + gen - e[i].age) & 0xf8) * 2)
            r = &e[i];
    return r;
}

int main(void)
{
    struct entry e[3] = {{11, 5, 1, -4}, {22, 9, 2, 300}, {33, 1, 9, 7}};
    int a[5] = {3, 40, 7, 2, 9}, b[5] = {3, 4, 5, 6, 7}, c[5] = {9, 9, 9, 99, 9};
    long sum = 0;

    for (unsigned short k = 0; k < 40; k++)
        sum = sum * 3 + find(e, k) + find_deep(e, k, k & 1);
    sum += two_exits(a, 1, 30) + two_exits(b, 4, 30) + two_exits(b, 0, 99) +
           two_exits(c, 0, 50);
    sum += after(a) + after(b);
    for (unsigned g = 0; g < 256; g += 17)
        sum = sum * 5 + (replace(e, (unsigned char)g) - e);
    printf("%ld\n", sum);
    return 0;
}
