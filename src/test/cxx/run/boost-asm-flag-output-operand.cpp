/* cxx-run-requires: cpu=x86_64 */
// Flag output operands "=@cc<cond>" of inline asm (boost/atomic/detail/extra_ops_gcc_x86.hpp).
static inline bool bit_test_and_set(unsigned *p, unsigned bit)
{
    bool r;
    __asm__ __volatile__("lock; btsl %2, %1" : "=@ccc"(r), "+m"(*p) : "Ir"(bit) : "memory");
    return r;
}
static inline bool is_zero_after_dec(int *p)
{
    bool z;
    __asm__ __volatile__("lock; decl %1" : "=@ccz"(z), "+m"(*p) : : "memory");
    return z;
}
int main()
{
    unsigned v = 0;
    if (bit_test_and_set(&v, 3)) return 1;
    if (!bit_test_and_set(&v, 3)) return 2;
    int n = 2;
    if (is_zero_after_dec(&n)) return 3;
    if (!is_zero_after_dec(&n)) return 4;
    return v == 8 ? 0 : 5;
}
