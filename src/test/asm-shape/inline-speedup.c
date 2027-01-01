/* A call that takes a large part of the time its caller and its callee take together is inlined at -O3, although the
 * callee is large: `whole` does little on its usual way, and `narrow` little but the call.  In `busy`, whose loop takes
 * most of the time, the call stays.
 *
 * Why: limits of size alone kept CPython's wrappers (`PyLong_AsLong` of `PyLong_AsLongAndOverflow`, `PyNumber_Index`) as calls
 * of calls: 6 of nbody's 38 million, where gcc has none.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * NO-MATCH: narrow: whole
 * MATCH: busy: call.*whole
 */
struct number {
    long kind, digits;
    unsigned digit[4];
};
void failed(const char *, long);
struct number *convert(const struct number *);
void drop(struct number *);

long whole(const struct number *v, int *overflow)
{
    int converted = 0;
    *overflow = 0;
    if (!v) {
        failed("null", 0);
        return -1;
    }
    if (v->kind != 1) {
        v = convert(v);
        if (!v)
            return -1;
        converted = 1;
    }
    long result;
    if (v->digits < 2) {
        result = v->digit[0];
    } else {
        unsigned long x = v->digit[0] | (unsigned long)v->digit[1] << 30;
        result = -1;
        if (v->digits > 2) {
            x |= (unsigned long)v->digit[2] << 60;
            if (v->digits > 3 || v->digit[2] >> 4) {
                *overflow = v->kind < 0 ? -1 : 1;
                failed("large", v->digits);
                goto end;
            }
        }
        if ((long)x >= 0)
            result = (long)x;
        else if (v->kind < 0 && x == 1ul << 63)
            result = -result - 1;
        else {
            *overflow = v->kind < 0 ? -1 : 1;
            failed("sign", v->kind);
        }
    }
end:
    if (converted)
        drop((struct number *)v);
    return result;
}

long narrow(const struct number *v)
{
    int overflow;
    long result = whole(v, &overflow);
    if (overflow)
        failed("overflow", result);
    return result;
}

long busy(const struct number *v, const long *p, long n)
{
    int overflow;
    long sum = 0;
    for (long i = 0; i < n; i++)
        sum = sum * 31 + (p[i] ^ (sum >> 7));
    return sum + whole(v, &overflow) + overflow;
}
