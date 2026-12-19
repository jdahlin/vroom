/* cxx-run-flags: -std=c++20 */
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
struct gen {
    struct promise_type {
        int current = 0;
        gen get_return_object() { made++; return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always yield_value(int v) { current = v; return {}; }
        void return_void() {}
        void unhandled_exception() {}
        ~promise_type() { destroyed++; }
    };
    std::coroutine_handle<promise_type> h;
};
struct adder {
    int n;
    bool await_ready() const noexcept { return n > 100; }
    void await_suspend(std::coroutine_handle<>) const noexcept { steps++; }
    int await_resume() const noexcept { return n + 1; }
};
gen counter(int from, int to)
{
    int total = 0;
    for (int i = from; i < to; i++) {
        total += co_await adder{i};
        co_yield total;
    }
    co_yield -1;
}
int main()
{
    gen g = counter(1, 4);
    int seen[8], n = 0;
    while (true) {
        g.h.resume();
        if (g.h.done())
            break;
        /* the promise follows the two function pointers */
        seen[n++] = __builtin_coro_promise(g.h.frame, __alignof(int), false) ? *(int *)((char *)g.h.frame + 16) : 0;
    }
    g.h.destroy();
    /* the suspensions: the initial one, then an await and a yield for each of the three values, then the last yield */
    return !(made == 1 && destroyed == 1 && steps == 3 && n == 7 && seen[1] == 2 && seen[3] == 5 && seen[5] == 9 && seen[6] == -1);
}
