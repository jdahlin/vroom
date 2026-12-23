/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* __has_builtin answers 1 for __builtin_coro_noop, which the front end has:
   libc++'s noop coroutine_handle declares its handle only then */
#if __has_builtin(__builtin_coro_noop)
void *handle()
{
    return __builtin_coro_noop();
}
#endif

int main()
{
    void *h = handle();
    __builtin_coro_resume(h);
    __builtin_coro_destroy(h);
    return __builtin_coro_done(h) || !h;
}
