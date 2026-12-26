/* [dcl.fct.def.coroutine]/11: a coroutine destroyed where it is suspended inside an aggregate, an array, a braced
   list, a lambda's captures or a new-expression destroys the parts made so far; and one that await_suspend destroys */
extern "C" int printf(const char *, ...);
extern "C" void *malloc(unsigned long);
extern "C" void free(void *);
namespace std
{
using size_t = decltype(sizeof 0);
template <class E> struct initializer_list {
    const E *begin_;
    size_t size_;
    const E *begin() const
    {
        return begin_;
    }
    const E *end() const
    {
        return begin_ + size_;
    }
};
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void *at = nullptr;
    static coroutine_handle from_address(void *p) noexcept
    {
        return {p};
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
};
template <class P> struct coroutine_handle {
    void *at = nullptr;
    static coroutine_handle from_address(void *p) noexcept
    {
        return {p};
    }
    operator coroutine_handle<>() const noexcept
    {
        return {at};
    }
};
} // namespace std
void *operator new(std::size_t size)
{
    return malloc(size);
}
void operator delete(void *p) noexcept
{
    free(p);
}
void operator delete(void *p, std::size_t) noexcept
{
    free(p);
}
void operator delete[](void *p) noexcept
{
    free(p);
}

int alive;
struct T {
    int number;
    T(int n) : number(n)
    {
        alive++;
    }
    T(const T &o) : number(o.number)
    {
        alive++;
    }
    ~T()
    {
        alive--;
        printf(" ~%d", number);
    }
};

struct Always {
    bool await_ready() noexcept
    {
        return false;
    }
    void await_suspend(std::coroutine_handle<>) noexcept
    {
    }
    void await_resume() noexcept
    {
    }
};
/* a number, after a suspension */
struct Later : Always {
    int number;
    Later(int n) : number(n)
    {
    }
    int await_resume() noexcept
    {
        return number;
    }
};
struct Destroyed : Always {
    void await_suspend(std::coroutine_handle<> h) noexcept
    {
        h.destroy();
    }
};

struct Task {
    struct promise_type {
        /* [dcl.fct.def.coroutine]/9: the coroutine's parameters, too */
        template <class... A> static void *operator new(std::size_t size, A &&...)
        {
            printf("(%d)", static_cast<int>(sizeof...(A)));
            return malloc(size);
        }
        static void operator delete(void *p)
        {
            free(p);
        }
        Task get_return_object()
        {
            return {__builtin_coro_promise(this, alignof(promise_type), true)};
        }
        Always initial_suspend() noexcept
        {
            return {};
        }
        Always final_suspend() noexcept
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
    void *at;
};

struct Aggregate {
    T a, b, c;
};
struct Outer {
    T first;
    Aggregate in;
};
int use(const Aggregate &a)
{
    return a.a.number;
}

Task aggregate(int)
{
    Aggregate a{T(1), T(co_await Later(2)), T(3)};
    co_await Always();
}
Task nested(int, int)
{
    Outer o{T(1), {T(2), T(co_await Later(3)), T(co_await Later(4))}};
}
Task argument()
{
    use(Aggregate{T(1), T(2), T(co_await Later(3))});
}
Task array()
{
    T a[3] = {T(1), T(2), T(co_await Later(3))};
}
Task list()
{
    for (const T &t : {T(1), T(2), T(co_await Later(3))})
        printf(" %d", t.number);
}
Task captured()
{
    auto f = [a = T(1), b = T(co_await Later(2)), c = T(3)] { return a.number; };
    f();
}
Task allocated()
{
    T *p = new T[2]{T(1), T(co_await Later(2))};
    delete[] p;
}
Task chosen(bool which)
{
    Aggregate a = which ? Aggregate{T(1), T(co_await Later(2)), T(3)} : Aggregate{T(4), T(5), T(co_await Later(6))};
}
Task looped()
{
    for (int i = 0; i < 2; i++) {
        T outside(9);
        Aggregate a{T(i), T(co_await Later(i + 10)), T(20)};
    }
}
Task itself()
{
    T t(1);
    Aggregate a{T(2), T(3), (co_await Destroyed(), T(4))};
}

void run(const char *name, Task (*start)())
{
    /* destroyed after each number of resumptions */
    for (int steps = 0; steps < 4; steps++) {
        printf("%s %d:", name, steps);
        Task t = start();
        bool done = false;
        for (int i = 0; i < steps && !done; i++) {
            std::coroutine_handle<>{t.at}.resume();
            done = __builtin_coro_done(t.at);
        }
        printf(" |");
        std::coroutine_handle<>{t.at}.destroy();
        printf(" -> %d\n", alive);
        if (done)
            break;
    }
}

int main()
{
    run("aggregate", [] { return aggregate(1); });
    run("nested", [] { return nested(1, 2); });
    run("argument", argument);
    run("array", array);
    run("list", list);
    run("captured", captured);
    run("allocated", allocated);
    run("first", [] { return chosen(true); });
    run("second", [] { return chosen(false); });
    run("looped", looped);
    Task t = itself();
    std::coroutine_handle<>{t.at}.resume();
    printf(" -> %d\n", alive);
    return alive;
}
