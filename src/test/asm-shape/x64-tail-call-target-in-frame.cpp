/* A tail call reads its target from memory itself (arch/x64/codegen/copies.cpp:
 * x64_load_call_fold_at), but not from the frame it has just left.
 *
 * Why: what is below rsp by then a signal handler may have overwritten.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: from_frame: jmpq\t\*[-0-9]*\(
 * NO-MATCH: from_either: jmpq\t\*[-0-9]*\(
 * MATCH: from_caller: jmpq\t\*[-0-9]*\(
 * MATCH: virtual_call: jmpq\t\*[-0-9]*\(
 */
struct S {
    long (*f)(long, long);
    long pad[40];
};
extern "C" long from_frame(const S *q, long i, long a, long b)
{
    S z[2] = {q[0], q[1]};
    return z[i & 1].f(a, b);
}
extern "C" long from_either(const S *q, long i, long a, long b)
{
    S z[2] = {q[0], q[1]};
    const S *p = q;
    if (i & 4)
        p = z;
    return p[i & 1].f(a, b);
}
extern "C" long from_caller(long a, long b, const S *q)
{
    return q->f(a, b);
}
struct V {
    virtual long g(long);
};
extern "C" long virtual_call(V *v, long a)
{
    return v->g(a);
}
