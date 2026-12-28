/* cxx-run-flags: -std=c++20 -fno-exceptions */
/* cxx-run-requires: os!=windows */
/* [dcl.fct.def.coroutine]/4: in a static member function of a class template
   with a dependent base, the promise's constructor takes a parameter of the
   class itself: which it is waits for the instantiation (Boost.Cobalt) */
extern "C" void *malloc(unsigned long);
extern "C" void free(void *);

namespace std
{
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void *at = nullptr;
    static coroutine_handle from_address(void *p) noexcept
    {
        coroutine_handle h;
        h.at = p;
        return h;
    }
    void *address() const noexcept
    {
        return at;
    }
    void resume() const
    {
        __builtin_coro_resume(at);
    }
    void destroy() const
    {
        __builtin_coro_destroy(at);
    }
    bool done() const noexcept
    {
        return __builtin_coro_done(at);
    }
    explicit operator bool() const noexcept
    {
        return at;
    }
};
template <class P> struct coroutine_handle : coroutine_handle<> {
    static coroutine_handle from_address(void *p) noexcept
    {
        coroutine_handle h;
        h.at = p;
        return h;
    }
    static coroutine_handle from_promise(P &p) noexcept
    {
        coroutine_handle h;
        h.at = __builtin_coro_promise(&p, alignof(P), true);
        return h;
    }
    P &promise() const
    {
        return *static_cast<P *>(__builtin_coro_promise(at, alignof(P), false));
    }
};
struct suspend_always {
    bool await_ready() noexcept
    {
        return false;
    }
    void await_suspend(coroutine_handle<>) noexcept
    {
    }
    void await_resume() noexcept
    {
    }
};
struct suspend_never : suspend_always {
    bool await_ready() noexcept
    {
        return true;
    }
};
} // namespace std

struct State {
    int count = 0;
};
struct Task {
    struct promise_type {
        State &state;
        template <class... Rest>
        promise_type(State &given, Rest &...) : state(given)
        {
            state.count += 1 + sizeof...(Rest);
        }
        Task get_return_object()
        {
            return {};
        }
        std::suspend_never initial_suspend() noexcept
        {
            return {};
        }
        std::suspend_never final_suspend() noexcept
        {
            return {};
        }
        void return_void()
        {
        }
        void unhandled_exception()
        {
        }
    };
};
template <int N> struct Base : State {
};
template <class T> struct Awaitable : Base<sizeof(T)> {
    template <int I> static Task run(Awaitable &self)
    {
        self.count += 10 * I;
        co_return;
    }
    static Task run_two(Awaitable &self, int)
    {
        self.count += 100;
        co_return;
    }
};

int main()
{
    Awaitable<int> a;
    Awaitable<int>::run<2>(a);
    if (a.count != 21)
        return 1;
    Awaitable<int>::run_two(a, 0);
    return a.count != 123;
}
