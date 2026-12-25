/* The prologue stands behind the early returns (shrink-wrapping, SPEC-vir.md 15.12).
 *
 * Why: Skia's SkPathPriv::IsRectContour and most of SkPath's queries answer from one compare, and saved
 * six registers first: path_isrect_empty_norect ran 1.6 times clang's cycles at -O1.
 *
 * change: a return in front of the frame (ORDER of the text: retq, then subq); its edges' moves and an
 * argument on the stack too; a return in front that is reached from behind has a copy with the epilogue.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: _Z5earlyPKii: retq(.|\n)*subq\t\$[0-9]+, %rsp
 * NO-MATCH: _Z5earlyPKii: subq\t\$[0-9]+, %rsp(.|\n)*testq\t%rdi, %rdi\n\tj(e|ne)
 * MATCH: _Z6sharedPKii: testq(.|\n)*retq(.|\n)*subq\t\$[0-9]+, %rsp(.|\n)*addq\t\$[0-9]+, %rsp
 * MATCH: _Z4manylllllll: retq(.|\n)*subq\t\$[0-9]+, %rsp
 * MATCH: _Z6choicePKddi: retq(.|\n)*subq\t\$[0-9]+, %rsp
 *
 * the rows of the unwind table follow the frame
 * MATCH: _Z5earlyPKii: retq(.|\n)*subq\t\$[0-9]+, %rsp\n\t\.cfi_def_cfa_offset
 *
 * keep, never: a frame every path needs is made at the entry; so is one needed in a loop, once and
 * not in each round
 * NO-MATCH: _Z6alwaysPKi: test(.|\n)*subq\t\$[0-9]+, %rsp
 * NO-MATCH: _Z4loopPKii: \.LBB(.|\n)*callq(.|\n)*subq\t\$[0-9]+, %rsp
 *
 * keep, todo: a result in memory (its address is stored at the entry), a frame with rbp (alloca)
 * NO-MATCH: _Z6recordPKi: retq(.|\n)*subq\t\$[0-9]+, %rsp
 * NO-MATCH: _Z5allocPKii: retq(.|\n)*pushq\t%rbp
 */
int g(int);
void use(void *);
int early(const int *p, int n)
{
    if (!p)
        return -1;
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += g(p[i]) * n;
    return sum;
}
int shared(const int *p, int n)
{
    if (!p)
        return -1;
    int sum = 0;
    for (int i = 0; i < n; i++) {
        int v = g(p[i]);
        if (v < 0)
            return -1;
        sum += v;
    }
    return sum;
}
long many(long a, long b, long c, long d, long e, long f, long h)
{
    if (!a)
        return h;
    return g(1) + a + b + c + d + e + f + h;
}
double choice(const double *p, double y, int k)
{
    double a = 1, b = y;
    if (k == 1)
        a = p[0], b = p[1];
    if (a < b)
        return a - b;
    return g(k) + a * b;
}
int always(const int *p)
{
    int k = g(3);
    if (p)
        return k + g(*p);
    return k;
}
int loop(const int *p, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        if (p[i])
            sum += g(p[i]);
    return sum;
}
struct Record {
    int a[8];
};
Record record(const int *p)
{
    Record r = {};
    if (!p)
        return r;
    r.a[0] = g(*p);
    return r;
}
int alloc(const int *p, int n)
{
    if (!p)
        return -1;
    void *q = __builtin_alloca(n);
    use(q);
    return *p;
}
