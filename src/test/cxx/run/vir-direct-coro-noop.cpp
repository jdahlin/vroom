// [ext:clang_builtin_functions] __builtin_coro_noop's handle is one frame,
// whichever function takes it.
// The frame is initialized statically: taking the handle writes nothing, so
// threads that take it do not race (seen here by a slot changed in between).
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((always_inline)) inline void *inlined()
{
    return __builtin_coro_noop();
}

__attribute__((noinline)) void *through()
{
    return inlined();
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
    if (written(direct) || written(through))
        return 2;
    void *h = through();
    if (__builtin_coro_done(h))
        return 1;
    __builtin_coro_resume(h);
    __builtin_coro_destroy(h);
    return 0;
}
