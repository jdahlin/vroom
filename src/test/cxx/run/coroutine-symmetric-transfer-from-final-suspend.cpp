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
    P &promise() const { return *static_cast<P *>(__builtin_coro_promise(frame, __alignof(P), false)); }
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
int order[8], n;
struct task {
    struct promise_type {
        std::coroutine_handle<> next = {__builtin_coro_noop()};
        task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        struct hand_over {
            bool await_ready() const noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) const noexcept { return h.promise().next; }
            void await_resume() const noexcept {}
        };
        hand_over final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
task step(int id)
{
    order[n++] = id;
    co_return;
}
int main()
{
    task a = step(1), b = step(2), c = step(3);
    a.h.promise().next = b.h;
    b.h.promise().next = c.h;
    /* one resume of the first runs all three: each final suspend point transfers to the next */
    a.h.resume();
    bool done = a.h.done() && b.h.done() && c.h.done();
    a.h.destroy();
    b.h.destroy();
    c.h.destroy();
    return !(done && n == 3 && order[0] == 1 && order[1] == 2 && order[2] == 3);
}
