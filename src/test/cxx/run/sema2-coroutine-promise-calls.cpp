/* cxx-run-flags: -std=c++20 -fno-exceptions */
/* cxx-run-requires: os!=windows */
/* [dcl.fct.def.coroutine]/3, [expr.await]/3: the promise type of an &&
   member function, await_transform a function object, return_void a pointer
   to a function; [temp.names]: a member template of a decltype's type */
extern "C" int printf(const char *, ...);

namespace std
{
template <class R, class... A> struct coroutine_traits;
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
};
template <class P> struct coroutine_handle : coroutine_handle<void> {
    static coroutine_handle from_address(void *p) noexcept
    {
        coroutine_handle h;
        h.at = p;
        return h;
    }
};
} // namespace std

template <class T> struct ready {
    T value;
    bool await_ready() noexcept
    {
        return true;
    }
    void await_suspend(std::coroutine_handle<>) noexcept
    {
    }
    T await_resume() noexcept
    {
        return value;
    }
};
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;

template <class... A> struct arguments {
    template <class... B>
    static constexpr bool are = same<arguments, arguments<B...>>;
    template <int N> static int times(int n)
    {
        return N * n;
    }
};
struct twice {
    int by;
    ready<int> operator()(int n) const
    {
        return {n * by};
    }
};
void ended()
{
    printf("return_void\n");
}
struct task {};
template <class... A> struct std::coroutine_traits<task, A...> {
    struct promise_type {
        twice await_transform{2};
        void (*return_void)() = ended;
        task get_return_object()
        {
            return {};
        }
        ready<int> initial_suspend()
        {
            return {0};
        }
        ready<int> final_suspend() noexcept
        {
            return {0};
        }
        void unhandled_exception()
        {
        }
        ready<arguments<A...>> yield_value(int)
        {
            return {};
        }
    };
};

struct of {
    task lvalue() &
    {
        auto traits = co_yield 0;
        static_assert(traits.are<of &>);
        printf("lvalue %d\n", co_await 21);
    }
    task rvalue(int) const &&
    {
        auto traits = co_yield 0;
        using type = decltype(traits);
        static_assert(type::are<const of &&, int>);
        printf("rvalue %d\n", type::times<3>(co_await 4));
    }
};
template <class T> struct templated {
    static task run(int n)
    {
        /* (not dependent: known where the template is defined) */
        auto traits = co_yield 0;
        using type = decltype(traits);
        static_assert(type::are<int>, "");
        static_assert(!type::are<templated &, int>);
        printf("templated %d %d\n", co_await n, int(sizeof(T)));
        co_return;
    }
};

int main()
{
    of o;
    o.lvalue();
    static_cast<const of &&>(o).rvalue(1);
    templated<char>::run(5);
}
