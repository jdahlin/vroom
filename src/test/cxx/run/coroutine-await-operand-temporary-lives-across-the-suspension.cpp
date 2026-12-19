/* cxx-run-flags: -std=c++20 -fvir-verify */
/* [expr.await], [class.temporary]/4: a temporary of the operand lives to the
   end of the full-expression, across the suspension (Boost.Cobalt's
   co_await inner() of a generator) */
namespace std {
template <class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void *frame;
    void resume() const { __builtin_coro_resume(frame); }
    void destroy() const { __builtin_coro_destroy(frame); }
    bool done() const { return __builtin_coro_done(frame); }
};
template <class P> struct coroutine_handle {
    void *frame;
    operator coroutine_handle<void>() const { return {frame}; }
    void resume() const { __builtin_coro_resume(frame); }
    void destroy() const { __builtin_coro_destroy(frame); }
    bool done() const { return __builtin_coro_done(frame); }
    static coroutine_handle from_promise(P &p) { return {__builtin_coro_promise(&p, __alignof(P), true)}; }
};
struct suspend_never {
    bool await_ready() const noexcept { return true; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
struct suspend_always {
    bool await_ready() const noexcept { return false; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
}
int made, destroyed, steps;
int live, destroyed_early;
struct tmp {
    tmp() { live++; }
    tmp(const tmp &) { live++; }
    ~tmp() { live--; }
    int v() const { return 1; }
};
struct task {
    struct promise_type {
        task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_never initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
struct later {
    int seen;
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    int await_resume() const noexcept { destroyed_early += live == 0; return 0; }
};
later make(const tmp &t) { return {t.v()}; }
task run()
{
    /* the temporary lives to the end of the full-expression, across the await */
    co_await make(tmp());
    int during = live;
    (void)during;
}
int main()
{
    task t = run();
    int before = live;
    t.h.resume();
    t.h.destroy();
    return !(before == 1 && destroyed_early == 0 && live == 0);
}
