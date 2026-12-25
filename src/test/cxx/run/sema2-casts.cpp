/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.cast], [expr.type.conv], [expr.static.cast] and
   [expr.reinterpret.cast] of arithmetic types, to bool from a pointer,
   to void; constants folded through them */
int truncated(double d) { return (int)d; }
unsigned char low(int i) { return static_cast<unsigned char>(i); }
double ratio(int a, int b) { return double(a) / b; }
bool set(int *p) { return (bool)p; }
int same(int i) { return reinterpret_cast<int>(i); }
int counted() { return 1; }
constexpr int folded = (int)3.9 + static_cast<char>(300) + int(2.5);
int differs(double got, double want) { return got != want; }
int main()
{
    int i = 7;
    (void)counted();
    static_cast<void>(i);
    int r = differs(truncated(-2.75), -2) + differs(low(259), 3) +
            differs(ratio(7, 2), 3.5) + !set(&i) + set(0) + differs(same(5), 5) +
            differs(folded, 3 + 44 + 2) +
            differs((float)0.1, 0.1f) + differs(long(i) * 3, 21);
    return r;
}
