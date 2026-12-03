/* [stmt.label]/1, [stmt.dcl]/2: a declaration after a case label lives until
   the switch's block ends, not just its own statement: a and b stay live
   while the later expressions use them (V8's FutexEmulation::WaitAsync). */
struct H { long *p; long get() const { return *p; } };
__attribute__((noinline)) long *cell(long v) { static long c[4]; c[v & 3] = v; return &c[v & 3]; }
__attribute__((noinline)) long sum(long a, long b) { return a * 10 + b; }
__attribute__((noinline)) long f(int k)
{
    long r = 0;
    switch (k) {
    case 0:
        r = 1;
        break;
    case 1:
        H a{cell(1)};
        H b{cell(2)};
        r = sum(a.get(), b.get());
        r += sum(a.get(), H{cell(3)}.get());
        break;
    }
    return r;
}
int main() { return f(1) != 12 + 13; }
