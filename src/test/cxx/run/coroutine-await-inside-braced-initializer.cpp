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
struct pair_holder { box x; int y; };
struct ready { bool await_ready() const noexcept { return true; } void await_suspend(std::coroutine_handle<>) const noexcept {} int await_resume() const noexcept { return 3; } };
int result;
gen g2(int k)
{
    /* the awaits are elements of aggregate initializers */
    box b{co_await ready(), k};
    pair_holder p{{co_await ready(), 1}, 2};
    result = b.a * 100 + b.b * 10 + p.x.a + p.x.b + p.y;
    co_return;
}
int main()
{
    gen g = g2(4);
    g.h.resume();
    return !(result == 3 * 100 + 40 + 3 + 1 + 2);
}
