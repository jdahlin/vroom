/* an int read in the loop and added to 16-bit elements: every lane gets its low half, not the two halves in turn */
extern void abort(void);

__attribute__((noinline)) void add_loaded(unsigned short *restrict a,
                                          const int *restrict p)
{
    for (long i = 0; i < 16; i++)
        a[i] += *p;
}

int main(void)
{
    unsigned short a[16];
    int v = 0x12345;
    for (int i = 0; i < 16; i++)
        a[i] = i;
    add_loaded(a, &v);
    for (int i = 0; i < 16; i++)
        if (a[i] != 0x2345 + i)
            abort();
    return 0;
}
