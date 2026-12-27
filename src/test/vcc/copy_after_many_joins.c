/* A copy loop whose pointer comes from joins of many paths, one behind the other: compiled in time
   that grows with the paths, not with their products. */
void abort(void);
int calls;

#define X(i)                                                                   \
    case i:                                                                    \
        calls += (i);                                                           \
        p += (i) * (i) % 7;                                                    \
        break;
#define TEN(i) X(i) X(i + 1) X(i + 2) X(i + 3) X(i + 4) X(i + 5) X(i + 6) X(i + 7) X(i + 8) X(i + 9)
#define PATHS(k)                                                               \
    switch (x[k]) {                                                            \
        TEN(0) TEN(10) TEN(20) TEN(30) TEN(40) TEN(50)                         \
    }

__attribute__((noinline)) void copy(int *x, char *p, char *q, int n)
{
    PATHS(0)
    PATHS(1)
    PATHS(2)
    PATHS(3)
    PATHS(4)
    PATHS(5)
    for (int i = 0; i < n; i++)
        p[i] = q[i];
}

int main(void)
{
    int x[6] = {1, 2, 3, 4, 5, 60};
    char to[64] = {0};
    copy(x, to, "abc", 3);
    /* 1 + 4 + 2 + 2 + 4 */
    if (calls != 15 || to[12] || to[13] != 'a' || to[15] != 'c' || to[16])
        abort();
    return 0;
}
