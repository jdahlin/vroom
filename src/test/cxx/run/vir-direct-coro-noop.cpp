// [ext:clang_builtin_functions] __builtin_coro_noop's handle is one frame in
// both lowerings, so a handle from a function of either is resumed and
// destroyed by the other.
// The frame is initialized statically: taking the handle writes nothing, so
// threads that take it do not race (seen here by a slot changed in between).
/* cxx-run-vflags: -fvir-cxx=on */
__attribute__((always_inline)) inline void *labelled()
{
    /* (the direct builder declines an asm in an always_inline body) */
    asm("");
    return __builtin_coro_noop();
}

__attribute__((noinline)) void *declined()
{
    return labelled();
}

__attribute__((noinline)) void *direct()
{
    return __builtin_coro_noop();
}

static int written(void *(*take)())
{
    void **slots = static_cast<void **>(take());
    void *resume = slots[0], *destroy = slots[1];
    slots[0] = slots[1] = nullptr;
    take();
    if (slots[0] || slots[1])
        return 1;
    slots[0] = resume;
    slots[1] = destroy;
    return 0;
}

int main()
{
    if (written(direct) || written(declined))
        return 2;
    void *h = declined();
    if (__builtin_coro_done(h))
        return 1;
    __builtin_coro_resume(h);
    __builtin_coro_destroy(h);
    return 0;
}
