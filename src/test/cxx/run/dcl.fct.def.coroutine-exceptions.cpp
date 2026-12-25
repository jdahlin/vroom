/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [dcl.fct.def.coroutine]/5, /14, /15: exceptions of the body, of what is
   before it, and of unhandled_exception() */
extern "C" int printf(const char *, ...);

namespace std
{
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P> struct coroutine_handle {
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
    static coroutine_handle from_promise(P &p) noexcept
    {
        return from_address(__builtin_coro_promise(&p, alignof(P), true));
    }
};
} // namespace std

int stage;
struct Object {
    int n;
    Object(int n) : n(n)
    {
        if (stage == n)
            throw n;
    }
    Object(Object &&o) : n(o.n + 1)
    {
        if (stage == n)
            throw n;
    }
    ~Object()
    {
        printf("~%d ", n);
    }
};
struct Awaiter {
    int n;
    bool await_ready() noexcept(false)
    {
        if (stage == n)
            throw n;
        return n < 60;
    }
    template <class H> void await_suspend(H)
    {
        if (stage == n + 1)
            throw n + 1;
    }
    int await_resume()
    {
        if (stage == n + 2)
            throw n + 2;
        return n;
    }
};
struct Always {
    bool await_ready() noexcept
    {
        return false;
    }
    template <class H> void await_suspend(H) noexcept
    {
    }
    void await_resume() noexcept
    {
    }
};
struct Result {
    struct promise_type {
        Object object{10};
        void *operator new(unsigned long n)
        {
            printf("new ");
            return ::operator new(n);
        }
        void operator delete(void *p)
        {
            printf("delete ");
            ::operator delete(p);
        }
        Result get_return_object()
        {
            if (stage == 20)
                throw 20;
            return {std::coroutine_handle<promise_type>::from_promise(*this).at};
        }
        Awaiter initial_suspend()
        {
            return {30};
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
            printf("unhandled ");
            if (stage % 2)
                throw;
        }
    };
    void *frame;
};

Result f(Object parameter)
{
    Object local(40);
    int got = co_await Awaiter{50};
    try {
        Object inner(got + 2);
        got += co_await Awaiter{60};
    } catch (long) {
        printf("wrong ");
    }
    printf("resumed %d ", got);
    if (stage == 70 || stage == 71)
        throw stage;
}

void call(int n)
{
    printf("%d: ", n);
    stage = n;
    void *frame = nullptr;
    try {
        frame = f(Object(2)).frame;
        printf("| ");
        if (!__builtin_coro_done(frame))
            __builtin_coro_resume(frame);
        printf("| ");
    } catch (int i) {
        printf("caught %d ", i);
    }
    if (frame) {
        printf("%d ", __builtin_coro_done(frame));
        __builtin_coro_destroy(frame);
    }
    printf("\n");
}

int main()
{
    /* 3: the parameter's copy; 10: the promise; 20: its result; 30-32: the
       initial suspend point; 40-71: the body, whose odd ones are rethrown */
    int stages[] = {0, 3, 10, 20, 30, 32, 40, 52, 60, 61, 62, 70, 71};
    for (int n : stages)
        call(n);
}
