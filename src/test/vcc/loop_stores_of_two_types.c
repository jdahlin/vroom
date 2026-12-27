/* A loop's stores through two pointers of different types stay in their order: memory from malloc
   has the type of the last store (6.5p6), and both pointers may be one address. */
void *malloc(unsigned long);
void abort(void);

__attribute__((noinline)) void both(int *p, float *q, int n)
{
    int i = 0;
    do {
        if (i & 1)
            *p = i;
        else
            *p = i + 7;
        *q = (float)i + 0.5f;
    } while (++i < n);
}

int main(void)
{
    void *m = malloc(4);
    both(m, m, 5);
    if (*(float *)m != 4.5f)
        abort();
    return 0;
}
