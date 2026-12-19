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
/* [dcl.fct.def.coroutine]/9-12: the frame is allocated by the promise's
   operator new, called with the parameters (Boost.Cobalt's fork) and freed by
   its operator delete: the memory is the arena's, not the heap's */
struct arena {
    alignas(16) char bytes[512];
    int allocations = 0, frees = 0;
};
struct task {
    struct promise_type {
        template <class State, class... Rest>
        void *operator new(decltype(sizeof(0)) size, State &st, Rest &&...)
        {
            st.allocations++;
            return st.bytes;
        }
        void operator delete(void *) noexcept {}
        arena *state;
        template <class... Rest> promise_type(arena &st, Rest &...) : state(&st) {}
        task get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() noexcept { return {}; }
        struct fin {
            bool await_ready() const noexcept { return false; }
            void await_suspend(std::coroutine_handle<> h) const noexcept { h.destroy(); }
            void await_resume() const noexcept {}
        };
        fin final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
task run(arena &a, int) { co_return; }

int frees_made;
struct counted {
    struct promise_type {
        void *operator new(decltype(sizeof(0)) size) { return ::operator new(size); }
        void operator delete(void *p, decltype(sizeof(0))) noexcept
        {
            frees_made++;
            ::operator delete(p);
        }
        counted get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
};
counted once() { co_return; }

int main()
{
    arena a;
    task t = run(a, 1);
    /* the frame ended inside the arena and is destroyed: done() reads its
       resume pointer, null at the final suspend point */
    bool done = t.h.done();
    counted c = once();
    c.h.destroy();
    return !(a.allocations == 1 && done && frees_made == 1);
}
