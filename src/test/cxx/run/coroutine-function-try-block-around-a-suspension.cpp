/* cxx-run-flags: -std=c++20 -fexceptions */
/* [dcl.fct.def.coroutine]/5, [except.pre]/1: a coroutine whose body is a
   function-try-block catches what the body throws before and after a
   suspension (Boost.Cobalt's tests: CO_TEST_CASE(...) try { ... } catch (...) {}) */
namespace std {
template <class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void *frame;
    static coroutine_handle from_address(void *p) { return {p}; }
    void *address() const { return frame; }
    void resume() const { __builtin_coro_resume(frame); }
    void destroy() const { __builtin_coro_destroy(frame); }
    bool done() const { return __builtin_coro_done(frame); }
};
template <class P> struct coroutine_handle {
    void *frame;
    static coroutine_handle from_address(void *p) { return {p}; }
    void *address() const { return frame; }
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
} // namespace std

static int caught = 0;
static int finished = 0;

struct task {
    struct promise_type {
        task get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() noexcept { return {}; }
        std::suspend_never final_suspend() noexcept { return {}; }
        void return_void() { finished++; }
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> handle;
};

static std::coroutine_handle<> parked;

struct park {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> h) const noexcept { parked = h; }
    int await_resume() const { return 3; }
};

struct thrower {
    bool await_ready() const noexcept { return true; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    int await_resume() const { throw 5; }
};

task before()
try {
    co_await thrower{};
} catch (int v) {
    caught += v;
}

task after()
try {
    int got = co_await park{};
    if (got == 3)
        throw 10;
} catch (int v) {
    caught += v;
}

int main()
{
    before();
    if (caught != 5 || finished != 1)
        return 1;
    after();
    if (caught != 5)
        return 2;
    parked.resume();
    return caught == 15 && finished == 2 ? 0 : 3;
}
