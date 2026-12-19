/* cxx-run-flags: -std=c++20 -fexceptions -fvir-verify */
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
struct sink {
    int total = 0;
    template <int K, class V> int emplace(V &&v)
    {
        total = K * 1000 + v;
        return total;
    }
};
template <int K> sink &get(sink &s)
{
    return s;
}
gen run(sink *s)
{
    /* the object (a call's result) is held across the await */
    get<1>(*s).emplace<1>(co_await adder{40});
    co_yield s->total;
}
int main()
{
    sink s;
    gen g = run(&s);
    g.h.resume();
    g.h.resume();
    int total = s.total;
    g.h.destroy();
    return !(total == 1041);
}
