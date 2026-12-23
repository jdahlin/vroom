/* Several invokes share one landing pad with more values live into it than there are
   registers: an unwind edge carries no moves, so each is where every invoke left it
   ([except.handle]/8: the handler runs with the objects as they are). */
//% flags -fexceptions
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols (GCC_except_table, DW.ref.__gxx_personality_v0) */
extern "C" int printf(const char *, ...);
struct T { int v; T(int v) : v(v) { if (v == 100) throw 1; } ~T() { printf("D%d\n", v); } };
__attribute__((noinline)) int f(int x) { if (x == 1000) throw 2; return x + 1; }
__attribute__((noinline)) void g(int argc, int extra) {
    int s = 0;
    int v0 = argc * 2 + 4;
    int v1 = argc * 3 + 4;
    int v2 = argc * 4 + 4;
    int v3 = argc * 5 + 5;
    int v4 = argc * 6 + 7;
    int v5 = argc * 7 + 4;
    int v6 = argc * 8 + 8;
    int v7 = argc * 9 + 8;
 try {
s += v0 * v6;
if (v6 > v1) { s += f(v6); }
s += f(f(v5) * v7) + v3;
s += f(v0 + v4);
s += v2 * v3;
s += f(v6 + v4);
s += f(f(v0) * v6) + v4;
if (v4 > v4) { s += f(v4); }
s += f(extra);
 } catch (int q) { printf("c %d %d %d %d %d %d %d %d %d \n", q, v0,v1,v2,v3,v4,v5,v6,v7); }
 printf("%d\n", s);
}
int main(int argc, char **) {
    g(argc, 1);
    g(argc, 1000);
    g(argc + 1, 5);
}
