/* diag-flags: -x c++ -std=c++20 -c -o /dev/null */
/* diag-differs: vcc has no coroutine lowering yet: a function with co_return or co_yield is refused, not compiled as an ordinary function */
namespace std {
template <class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> { void *frame; };
template <class P> struct coroutine_handle { void *frame; operator coroutine_handle<void>() const { return {frame}; } };
}
struct aw {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
struct pair { int a, b; };
struct gen {
    struct promise_type {
        gen get_return_object() { return {}; }
        aw initial_suspend() { return {}; }
        aw final_suspend() noexcept { return {}; }
        void return_value(pair) {}
        aw yield_value(int) { return {}; }
        void unhandled_exception() {}
    };
};
gen f(int x)
{
    co_yield x;
    co_return {x, 2};
}
