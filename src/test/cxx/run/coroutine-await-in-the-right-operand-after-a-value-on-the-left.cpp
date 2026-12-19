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
struct gen {
    struct promise_type {
        gen get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
struct box { int a; int b; };
struct later { bool await_ready() const noexcept { return false; } void await_suspend(std::coroutine_handle<>) const noexcept {} int await_resume() const noexcept { return 3; } };
int result;
gen g2(int k)
{
    /* [expr.await]: the left operand's value is kept across the suspension */
    int i = k;
    bool same = i++ == co_await later();
    int sum = (k * 10) + co_await later();
    result = same * 1000 + sum * 10 + i;
    co_return;
}
int main()
{
    gen g = g2(3);
    g.h.resume();
    g.h.resume();
    g.h.resume();
    return !(result == 1000 + 330 + 4);
}
