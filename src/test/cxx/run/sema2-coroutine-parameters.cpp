/* cxx-run-flags: -std=c++20 -fno-exceptions */
/* cxx-run-requires: os!=windows */
/* [dcl.fct.def.coroutine]/13: a const parameter's copy is copied, another's
   moved; [class.free]/1: a member template operator new is static;
   [dcl.spec.auto]/15: a template's coroutine of deduced type that nothing
   instantiates */
extern "C" int printf(const char *, ...);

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

using size_t = decltype(sizeof 0);
extern "C" void *malloc(size_t);
extern "C" void free(void *);

struct never {
    bool await_ready() noexcept
    {
        return true;
    }
    void await_suspend(std::coroutine_handle<>) noexcept
    {
    }
    void await_resume() noexcept
    {
    }
};
struct task {
    struct promise_type {
        template <class... A> void *operator new(size_t size, A &&...)
        {
            printf("new, %d parameters\n", int(sizeof...(A)));
            return malloc(size);
        }
        template <class T> void operator delete(void *, T) = delete;
        void operator delete(void *at)
        {
            free(at);
        }
        task get_return_object()
        {
            return {};
        }
        never initial_suspend()
        {
            return {};
        }
        never final_suspend() noexcept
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

struct counted {
    int copied = 0, moved = 0;
    counted() = default;
    counted(const counted &o) : copied(o.copied + 1), moved(o.moved)
    {
    }
    counted(counted &&o) : copied(o.copied), moved(o.moved + 1)
    {
    }
};
struct copied_only {
    copied_only() = default;
    copied_only(const copied_only &)
    {
        printf("copied_only\n");
    }
    copied_only(copied_only &&) = delete;
};

task parameters(const counted a, counted b)
{
    printf("const %d %d, other %d %d\n", a.copied, a.moved, b.copied,
           b.moved);
    co_return;
}
task constant(const copied_only)
{
    co_return;
}
template <class T> auto deduced(T t)
{
    co_await t;
}
template <class T> struct members {
    auto deduced()
    {
        co_return;
    }
};

struct arena {
    static inline char storage[8];
    template <class T> void *operator new(size_t, T at)
    {
        return storage + at;
    }
};

int main()
{
    parameters(counted(), counted());
    copied_only c;
    constant(copied_only());
    members<int> m;
    (void)m;
    (void)c;
    printf("arena %d\n",
           int(reinterpret_cast<char *>(new (3) arena) - arena::storage));
}
