// <coroutine> [support.coroutine]
#if __cplusplus >= 202002L
#include <assert.h>
#include <coroutine>
#include <exception>
#include <unordered_set>

static int frames = 0;
template <class T> struct Generator {
    struct promise_type {
        T value{};
        promise_type()
        {
            ++frames;
        }
        ~promise_type()
        {
            --frames;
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
        std::suspend_always yield_value(T v)
        {
            value = v;
            return {};
        }
        void return_void()
        {
        }
        void unhandled_exception()
        {
            std::terminate();
        }
    };
    std::coroutine_handle<promise_type> h;
    Generator(std::coroutine_handle<promise_type> x) : h(x)
    {
    }
    Generator(const Generator &) = delete;
    ~Generator()
    {
        h.destroy();
    }
    bool next()
    {
        h.resume();
        return !h.done();
    }
};
static Generator<int> squares(int n)
{
    for (int i = 0; i != n; ++i)
        co_yield i *i;
}
struct Task {
};
template <> struct std::coroutine_traits<Task, int *> {
    struct promise_type {
        int *to;
        explicit promise_type(int *p) : to(p)
        {
        }
        Task get_return_object()
        {
            return {};
        }
        std::suspend_never initial_suspend()
        {
            return {};
        }
        std::suspend_never final_suspend() noexcept
        {
            return {};
        }
        void return_value(int v)
        {
            *to = v;
        }
        void unhandled_exception()
        {
        }
    };
};
static Task sets(int *)
{
    co_await std::suspend_never();
    co_return 9;
}

int main()
{
    int sum = 0;
    {
        Generator<int> g = squares(5);
        while (g.next())
            sum += g.h.promise().value;
        assert(frames == 1);
        const std::coroutine_handle<> h = g.h;
        assert(h == g.h && h && h.address() == g.h.address() &&
               std::coroutine_handle<>() < h);
        std::unordered_set<std::coroutine_handle<>> s = {h, h};
        assert(s.size() == 1);
    }
    assert(sum == 30 && frames == 0);
    int v = 0;
    sets(&v);
    assert(v == 9);
    const auto n = std::noop_coroutine();
    n.resume();
    assert(n && !n.done());
    const std::coroutine_handle<> e = n;
    e.resume();
    e.destroy();
}
#else
int main()
{
}
#endif
