/* A function declares the locals it reads and no others, those of one type in
 * a row; a result nobody reads is dropped.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O2
 * NO-MATCH: none: \t\.local
 * TEXT: dropped: drop
 * NO-MATCH: dropped: \t\.local
 * NO-TEXT: dropped: extend
 * NO-TEXT: dropped: local\.set
 * NO-MATCH: mixed: \.local\t.*i32.*(i64|f64).*i32
 * MATCH: field: local.get\t0\n\ti32.load\t12:p2align=2\n
 * NO-TEXT: field: i32\.add
 * MATCH: null: local.get\t0\n\tbr_if
 * NO-TEXT: null: i32\.ne
 * NO-TEXT: null: local\.set
 * TEXT: compare: i32\.lt_u
 * NO-TEXT: compare: i64\.
 */
int other(int);

int none(int a, int b)
{
    return a * b;
}
void dropped(int a)
{
    other(a);
}
double mixed(const int *p, const long long *q, const double *r, int n)
{
    int a = 0;
    long long b = 0;
    double c = 0;
    for (int i = 0; i < n; i++) {
        a += other(p[i]);
        b ^= q[i] * a;
        c += r[i] * (double)b;
    }
    return a + (double)b + c;
}

struct s {
    int a[4];
};
int field(struct s *p)
{
    return p->a[3];
}
/* (each way out returns: no local for the result) */
int null(struct s *p)
{
    if (!p)
        return -1;
    return other(p->a[0]);
}
/* (two numbers of 64 bits that are 32 wide) */
int compare(unsigned *a, unsigned *b)
{
    return (long long)*a < (long long)*b;
}
