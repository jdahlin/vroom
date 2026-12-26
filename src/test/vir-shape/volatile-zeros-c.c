// The zeros of a volatile object are stored whatever reads it: by volatile stores of words, past 128
// bytes by a volatile memcpy over itself.
// Why: they were a memset, which has no volatile bit, and were dropped.
// ROW: none
// COUNT: zeros: store\.8 .* volatile: 5
// COUNT: rest: store\.8 .* volatile: 5
// COUNT: array: store\.8 .* volatile: 5
// COUNT: many: memcpy .*, 480.* volatile: 1
struct M {
    long a[5];
};
void zeros(void)
{
    volatile struct M x = {{0}};
}
void rest(void)
{
    volatile struct M x = {{1}};
}
void array(void)
{
    volatile int x[10] = {0};
}
void many(void)
{
    volatile long x[60] = {0};
}
