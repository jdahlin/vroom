/* cxx-run-vflags: -fvir-cxx=only */
/* [expr.ass]/1: the right operand's value, not only its address, is taken
   before the left operand is evaluated, also for a type kept in memory. */
extern "C" int printf(const char *, ...);

typedef int V __attribute__((vector_size(16)));
V vsrc, vdst;
__int128 wsrc, wdst;

__attribute__((noinline)) V *vector_left()
{
    vsrc[0] = 2;
    return &vdst;
}

__attribute__((noinline)) __int128 *wide_left()
{
    wsrc = 2;
    return &wdst;
}

__attribute__((noinline)) void assigned()
{
    vsrc = V{1, 1, 1, 1};
    wsrc = 1;
    *vector_left() = vsrc;
    *wide_left() = wsrc;
    printf("%d %d\n", vdst[0], static_cast<int>(wdst));
}

int main() { assigned(); }
