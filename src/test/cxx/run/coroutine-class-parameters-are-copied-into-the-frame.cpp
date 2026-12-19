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
int constructed, moved, destroyed, seen_value;
struct token {
    int value;
    token(int v) : value(v) { constructed++; }
    token(token &&o) : value(o.value) { o.value = -1; moved++; }
    ~token() { destroyed++; }
};
struct pair_of { long a, b; };
struct task {
    struct promise_type {
        task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
task hold(token t, pair_of p, int extra)
{
    co_await std::suspend_always();
    /* the copies live in the frame: the caller's objects are gone */
    seen_value = t.value + static_cast<int>(p.a + p.b) + extra;
}
task make()
{
    return hold(token(10), {20, 30}, 5);
}
int main()
{
    task t = make();
    int before = destroyed;
    t.h.resume();
    t.h.resume();
    bool finished = t.h.done();
    int during = destroyed;
    t.h.destroy();
    /* the argument and its moved-from parameter were destroyed by the call, the copy by destroy() */
    return !(seen_value == 65 && finished && constructed == 1 && moved == 1 && before == 1 && during == 1 && destroyed == 2);
}
