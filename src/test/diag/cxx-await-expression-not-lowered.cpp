/* diag-flags: -x c++ -std=c++20 -c -o /dev/null */
/* diag-differs: vcc has no coroutine lowering yet: a function with a co_await is refused, not compiled as if it never suspended */
namespace std {
template <class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> { void *frame; };
template <class P> struct coroutine_handle { void *frame; operator coroutine_handle<void>() const { return {frame}; } };
}
struct aw {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    int await_resume() const noexcept { return 3; }
};
struct aw2 { aw operator co_await() const { return {}; } };
struct aw3 { aw operator co_await() const { return {}; } };
struct task {
    struct promise_type {
        task get_return_object() { return {}; }
        aw initial_suspend() { return {}; }
        aw final_suspend() noexcept { return {}; }
        void return_void() {}
        static void unhandled_exception() {}
        aw await_transform(int) { return {}; }
        aw await_transform(aw a) { return a; }
        aw await_transform(aw2) { return {}; }
        template <class T> aw await_transform(T *) { return {}; }
    };
};
task f()
{
    int a = co_await aw();
    int b = co_await aw2();
    int c = co_await 5;
    int d = co_await static_cast<char *>(0);
    (void)d;
    (void)a; (void)b; (void)c;
}
