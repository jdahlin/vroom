// An asm constraint with alternatives ("r,m") takes the union of their
// classes: libc++'s test support DoNotOptimize.
static int sink;

template <class T> inline void keep(const T &value)
{
    asm volatile("" : : "r,m"(value) : "memory");
}

template <class T> inline void keep_rw(T &value)
{
    asm volatile("" : "+r,m"(value) : : "memory");
}

int main()
{
    int a = 3;
    keep(a);
    keep_rw(a);
    sink = a;
    return sink == 3 ? 0 : 1;
}
