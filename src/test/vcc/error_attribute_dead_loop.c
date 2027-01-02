/* A call to an error() function in a loop whose condition is false whatever its operands (qemu's
   qemu_build_assert: while (!(sizeof(*p) <= 8)) qemu_build_not_reached()) is removed, as clang -O2 does;
   the same through an always_inline function and an unselected _Generic association. */
void bad(void) __attribute__((error("code path is reachable")));

#define build_assert(test) while (!(test)) bad()
#define atomic_read(ptr) ({ build_assert(sizeof(*(ptr)) <= 8); __atomic_load_n(ptr, __ATOMIC_RELAXED); })

static inline __attribute__((always_inline)) void *null_lockable(void *x)
{
#ifdef __OPTIMIZE__ /* (left at -O0, as by clang) */
    if (x != 0)
        bad();
#endif
    return 0;
}

static void *lockable(int *p)
{
    return _Generic((p), int *: (void *)p, void *: null_lockable(p));
}

int main(void)
{
    int value = 7, sum = 0;

    for (int i = 0; 1 > 2; i++)
        bad();
    sum += atomic_read(&value);
    return lockable(&value) != &value || sum != 7 || null_lockable(0) != 0;
}
