/* cxx-run-flags: -std=c++20 -fsema2 -fno-exceptions */
/* cxx-run-requires: os!=windows */
/* [dcl.fct.def.coroutine], [expr.await]: the frame, its parameters' copies,
   suspension, resumption, destruction and symmetric transfer */
extern "C" int printf(const char *, ...);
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

struct Trace {
    int n;
    Trace(int n) : n(n)
    {
        printf("T%d ", n);
    }
    Trace(const Trace &o) : n(o.n + 100)
    {
        printf("copy%d ", n);
    }
    Trace(Trace &&o) : n(o.n + 1000)
    {
        printf("move%d ", n);
    }
    ~Trace()
    {
        printf("~T%d ", n);
    }
};

/* a generator, whose promise is given the parameters */
struct Generator {
    struct promise_type {
        int value = 0;
        long given;
        promise_type(int n, Trace &t, const Trace &r, double, Trace &)
            : given(n + t.n + r.n)
        {
        }
        ~promise_type()
        {
            printf("~promise ");
        }
        Generator get_return_object()
        {
            return {std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_always initial_suspend()
        {
            return {};
        }
        std::suspend_always final_suspend() noexcept
        {
            return {};
        }
        std::suspend_always yield_value(int v)
        {
            value = v;
            return {};
        }
        void return_void()
        {
            printf("returned ");
        }
        void unhandled_exception()
        {
        }
    };
    std::coroutine_handle<promise_type> h;
};

Generator count(int n, Trace t, const Trace &r, double d, Trace)
{
    Trace local(1);
    for (int i = 0; i < n; i++) {
        Trace inner(10 + i);
        d += 0.5;
        co_yield i + static_cast<int>(d * 2);
        printf("[%d %d %d %d] ", t.n, r.n, local.n, inner.n);
    }
}

/* tasks that resume each other by jumps */
int frames;
bool fail;
/* (a promise's base class allocates its coroutine) */
struct Counted {
    void *operator new(unsigned long n) noexcept
    {
        if (fail)
            return nullptr;
        frames++;
        return malloc(n);
    }
    void operator delete(void *p, unsigned long n)
    {
        frames -= n > 0;
        free(p);
    }
};

template <class T> struct Task {
    struct promise_type;
    using Handle = std::coroutine_handle<promise_type>;
    struct Final : std::suspend_always {
        template <class P>
        std::coroutine_handle<>
        await_suspend(std::coroutine_handle<P> h) noexcept
        {
            return h.promise().next;
        }
    };
    struct promise_type : Counted {
        T value;
        std::coroutine_handle<> next;
        static Task get_return_object_on_allocation_failure()
        {
            return {};
        }
        Task get_return_object()
        {
            return {Handle::from_promise(*this)};
        }
        std::suspend_always initial_suspend()
        {
            return {};
        }
        Final final_suspend() noexcept
        {
            return {};
        }
        template <class U> void return_value(U &&u)
        {
            value = static_cast<U &&>(u);
        }
        void unhandled_exception()
        {
        }
    };
    Handle h;
    ~Task()
    {
        if (h)
            h.destroy();
    }
    bool await_ready()
    {
        return false;
    }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> from)
    {
        h.promise().next = from;
        return h;
    }
    T await_resume()
    {
        return h.promise().value;
    }
};

Task<int> leaf(int i)
{
    co_return i;
}

Task<long> sum(int n)
{
    /* (a coroutine by a statement never evaluated) */
    if constexpr (sizeof(n) == 1)
        co_await leaf(0);
    long s = 0;
    for (int i = 0; i < n; i++)
        s += co_await leaf(i) * (1 + co_await leaf(i) % 3);
    co_return s;
}

struct Point {
    long x[5];
    Task<Point> moved(float f, __int128 wide) const
    {
        Point p = *this;
        p.x[1] = co_await sum(10);
        p.x[2] = static_cast<long>(f);
        auto high = [this, wide](int shift) -> Task<int> {
            co_return static_cast<int>(wide >> shift) + static_cast<int>(x[0]);
        };
        p.x[3] = co_await high(64);
        co_return p;
    }
};

struct alignas(64) Aligned {
    char bytes[64];
};

template <class... A> Task<int> aligned(A... a)
{
    Aligned object{};
    int wrong = reinterpret_cast<unsigned long>(&object) % 64 != 0;
    int all = 0;
    ((all += co_await leaf(static_cast<int>(a))), ...);
    if (all > 5 ? co_await leaf(1) : co_await leaf(0))
        co_return all + 100 * wrong;
    co_return -all;
}

struct Root {
    struct promise_type {
        void get_return_object()
        {
        }
        std::suspend_never initial_suspend()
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
template <class... A> struct std::coroutine_traits<void, A...> : Root {
};

void root()
{
    printf("%ld\n", co_await sum(300000));
    const Point p = {{1, 2, 3, 4, 5}};
    Point q = co_await p.moved(2.5f, static_cast<__int128>(9) << 64);
    printf("%ld %ld %ld %ld %ld\n", q.x[0], q.x[1], q.x[2], q.x[3], q.x[4]);
    int one = co_await aligned(1, 2.0, 3L);
    printf("%d %d\n", one, co_await aligned(1.0f));
}

int main()
{
    Trace kept(5);
    Generator g = count(2, Trace(7), kept, 1.0, Trace(8));
    printf("\ngiven %ld\n", g.h.promise().given);
    for (g.h.resume(); !g.h.done(); g.h.resume())
        printf("got %d\n", g.h.promise().value);
    printf("\n");
    g.h.destroy();
    printf("\n");
    g = count(2, Trace(7), kept, 1.0, Trace(8));
    g.h.resume();
    printf("\n");
    g.h.destroy();
    printf("\n");
    root();
    fail = true;
    printf("%d\n", !leaf(1).h);
    printf("frames %d\n", frames);
}
