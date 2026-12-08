/* bench/debug-info.py: at -O0 an always_inline call inside two nested blocks
   with no statements of the outer one's own goes under the inner block, as
   clang's (both blocks have the same rows) */
static inline __attribute__((always_inline)) int twice(int x)
{
    return x * 2;
}

int f(int x)
{
    {
        {
            volatile int v = x;
            return twice(v);
        }
    }
}
