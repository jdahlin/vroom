/* cxx-run-flags: -std=gnu++20 */
// [impl.clang] an alloca with an asm label is the function of that name
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

#define spelled(x) #x
#define symbol(prefix, name) spelled(prefix) name

static long pool[8];
extern "C" void *alloca(decltype(sizeof 0))
    __asm__(symbol(__USER_LABEL_PREFIX__, "pool_alloca"));
extern "C" void *pool_alloca(decltype(sizeof 0))
{
    return pool;
}

int main()
{
    check(alloca(8) == pool);
    return 0;
}
