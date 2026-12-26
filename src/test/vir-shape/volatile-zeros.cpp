// The zeros of a volatile object are stored whatever reads it: by volatile stores of words, past 128
// bytes by a volatile memcpy over itself.
// Why: they were a memset, which has no volatile bit, and were dropped.  In C: volatile-zeros-c.c.
// ROW: none
// COUNT: zeros: store\.8 .* volatile: 5
// COUNT: value: store\.8 .* volatile: 5
// COUNT: many: memcpy .*, 480.* volatile: 1
struct M {
    long a[5];
};
extern "C" {
void zeros()
{
    volatile M x = {{0}};
}
void value()
{
    volatile M x{};
}
void many()
{
    volatile long x[60]{};
}
}
