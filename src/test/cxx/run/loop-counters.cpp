/* Loops whose int counter indexes arrays, up to a count from outside: counts that are zero, negative,
   and the ends of what an int holds; counters read behind the loop, stepping by more, going down. */
extern "C" int printf(const char *, ...);
struct Large { int v[6]; };
struct S { int n; int *p; };
[[gnu::noinline]] int sum(const int *p, int n) { int r = 0; for (int i = 0; i < n; i++) r = r * 3 + p[i]; return r; }
[[gnu::noinline]] int from(const int *p, int a, int n) { int r = 0; for (int i = a; i < n; i++) r = r * 3 + p[i]; return r; }
[[gnu::noinline]] int behind(const Large *p, int n, int *last) { int r = 0, i; for (i = 0; i < n; i++) r = r * 3 + p[i].v[2]; *last = i; return r; }
[[gnu::noinline]] int by_two(const int *p, int n) { int r = 0; for (int i = 0; i <= n; i += 2) r = r * 3 + p[i]; return r; }
[[gnu::noinline]] int down(const int *p, int n) { int r = 0; for (int i = n; i > 0; i--) r = r * 3 + p[i - 1]; return r; }
[[gnu::noinline]] int two(const Large *p, const char *c, int n) { int r = 0; for (int i = 0; i < n; i++) r = r * 3 + p[i].v[1] + c[i]; return r; }
[[gnu::noinline]] int through(const S *s) { int r = 0; for (int i = 0; i < s->n; i++) r = r * 3 + s->p[i]; return r; }
[[gnu::noinline]] int grows(S *s) { int r = 0; for (int i = 0; i < s->n; i++) { r = r * 3 + s->p[i]; if (i == 2) s->n = 5; } return r; }
/* the first index is the least int there is: the address is made from 64 bits */
[[gnu::noinline]] int low(const char *base, int a, int n) { int r = 0; for (int i = a; i < n; i++) r = r * 3 + base[i - -2147483647L]; return r; }
/* the bound is the largest: the loop leaves by the break */
[[gnu::noinline]] int high(const int *p) { int r = 0; for (int i = 0; i < 2147483647; i++) { if (p[i] == 9) break; r = r * 3 + p[i]; } return r; }
[[gnu::noinline]] unsigned wraps(const int *p, unsigned a, unsigned n) { unsigned r = 0; for (unsigned i = a; i != n; i++) r = r * 3 + p[i & 7]; return r; }
[[gnu::noinline]] void nest(int *to, const Large *p, int n, int m) { for (int i = 0; i < n; i++) for (int j = 0; j < m; j++) to[i] += p[i].v[j] * (i + j); }

int main()
{
    int p[] = {4, 1, 7, 3, 8, 2, 6, 9};
    Large l[8];
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 6; j++)
            l[i].v[j] = i * 10 + j;
    for (int n = -2; n < 8; n++) {
        int last = -1, to[8] = {};
        S s = {n, p}, g = {n, p};
        printf("%d %d %d ", sum(p, n), from(p, 1, n), behind(l, n, &last));
        printf("%d %d %d ", last, n < 7 ? by_two(p, n) : 0, down(p, n));
        printf("%d %d %d ", two(l, "abcdefgh", n), through(&s), grows(&g));
        nest(to, l, n, 6);
        printf("%d %d %u\n", to[1], to[6], wraps(p, 4294967290u, unsigned(n)));
    }
    printf("%d %d\n", low("hello", -2147483647, -2147483643), high(p));
}
