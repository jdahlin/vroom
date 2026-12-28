/* What straight code computes twice alike is computed once, in two lanes.
 *
 * Why: the elements of small matrices, complex numbers and the terms of a polynomial are written
 * out one by one, and clang does them two at a time (llvm-test-suite: matmul_f64_4x4 took 1.9
 * times as long, flops-7 1.5, oourafft 1.4).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: row: mulpd[^:]*addpd
 * NO-MATCH: row: mulsd|addsd
 * MATCH: butterfly: addpd
 * MATCH: butterfly: subpd
 * NO-MATCH: butterfly: addsd|subsd
 * COUNT: quotients: divpd: 1
 * COUNT: quotients: divsd: 1
 * MATCH: scaled_index: mulpd[^:]*addpd
 * NO-MATCH: scaled_index: mulsd|addsd
 * NO-MATCH: product_of_product: mulpd
 * NO-MATCH: loaded_after: mulpd
 */
void row(double *r, const double *a, const double *b)
{
    double x = a[0] * b[0] + a[1] * b[2];
    double y = a[0] * b[1] + a[1] * b[3];

    r[0] = x;
    r[1] = y;
}

void butterfly(double *a, double *b)
{
    double re = a[0] + b[0], im = a[1] + b[1];
    double dre = a[0] - b[0], dim = a[1] - b[1];

    a[0] = re;
    a[1] = im;
    b[0] = dre - dim;
    b[1] = dim + dre;
}

/* two of the three divisions; the sum is made in the order it is written */
double quotients(double s, double x, double u, double w)
{
    return s - w / (x + w) - x / (u + w) - u / (x * u + w);
}

void scaled_index(double *a, const double *b, int i, double k)
{
    double x = b[i] * k + b[i], y = b[i + 1] * k + b[i + 1];

    a[i] = x;
    a[i + 1] = y;
}

/* the second value is made of the first */
void product_of_product(double *r, double x, double k)
{
    double y = x * k;

    r[0] = y;
    r[1] = y * k;
}

/* r[0] may be p[1] */
void loaded_after(double *r, const double *p)
{
    r[0] = p[0] * p[0] + p[0];
    r[1] = p[1] * p[1] + p[1];
}
