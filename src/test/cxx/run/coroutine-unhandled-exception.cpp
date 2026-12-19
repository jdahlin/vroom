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
/* [dcl.fct.def.coroutine]/4: an exception from the body is caught and given to
   the promise's unhandled_exception, then the coroutine ends at its final
   suspend point (Boost.Cobalt's promise) */
int handled, finished;
bool rethrow_it;
struct task {
    struct promise_type {
        task get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() noexcept { return {}; }
        struct fin {
            bool await_ready() const noexcept { return false; }
            void await_suspend(std::coroutine_handle<>) const noexcept { finished++; }
            void await_resume() const noexcept {}
        };
        fin final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception()
        {
            if (rethrow_it)
                throw;
            try {
                throw;
            } catch (int v) {
                handled += v;
                if (v == 9)
                    throw;
            }
        }
    };
    std::coroutine_handle<promise_type> h;
};
struct later {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
task before() { throw 5; co_return; }
task escapes() { throw 9; co_return; }
struct gen2 {
    struct promise_type {
        int seen = 0;
        gen2 get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always yield_value(int v)
        {
            seen = v;
            return {};
        }
        void return_value(int) {}
        void unhandled_exception() { handled += 100; }
    };
    std::coroutine_handle<promise_type> h;
};
struct error {
    const char *what;
    error(const char *w) : what(w) {}
    error(const error &o) : what(o.what) {}
    ~error() {}
};
gen2 yields_then_throws()
{
    co_yield 42;
    throw error("x");
    co_return 0;
}
task escapes_later()
{
    co_await later{};
    throw 9;
}
task after()
{
    co_await later{};
    throw 7;
}
int main()
{
    task a = before();
    bool done_a = a.h.done();
    task b = after();
    b.h.resume();
    bool done_b = b.h.done();
    a.h.destroy();
    b.h.destroy();
    /* an exception unhandled_exception rethrows leaves the resumption */
    int escaped = 0;
    rethrow_it = true;
    try {
        escapes();
    } catch (int v) {
        escaped = v;
    }
    task c = escapes_later();
    try {
        c.h.resume();
    } catch (int v) {
        escaped += v;
    }
    c.h.destroy();
    gen2 g = yields_then_throws();
    g.h.resume();
    g.h.resume();
    bool g_done = g.h.done();
    g.h.destroy();
    return !(handled == 112 && g_done && finished == 2 && done_a && done_b && escaped == 18);
}
