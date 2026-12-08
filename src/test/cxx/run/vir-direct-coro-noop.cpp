// [ext:clang_builtin_functions] __builtin_coro_noop's handle is one frame in
// both lowerings, so a handle from a function of either is resumed and
// destroyed by the other
/* cxx-run-vflags: -fvir-cxx=on */
__attribute__((always_inline)) inline void *labelled()
{
    goto next;
next:
    return __builtin_coro_noop();
}

__attribute__((noinline)) void *declined()
{
    return labelled();
}

int main()
{
    void *h = declined();
    if (__builtin_coro_done(h))
        return 1;
    __builtin_coro_resume(h);
    __builtin_coro_destroy(h);
    return 0;
}
