// The parts of a coroutine have blocks whose variables are in its frame: the
// entries are well formed all the same.
namespace std
{
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle {
    void *at;
    static coroutine_handle from_address(void *p) noexcept
    {
        return {p};
    }
};
} // namespace std

struct Always {
    bool await_ready() const noexcept
    {
        return false;
    }
    void await_suspend(auto) const noexcept
    {
    }
    void await_resume() const noexcept
    {
    }
};

struct Counter {
    struct promise_type {
        int value;
        Counter get_return_object()
        {
            return {this};
        }
        Always initial_suspend()
        {
            return {};
        }
        Always final_suspend() noexcept
        {
            return {};
        }
        Always yield_value(int v)
        {
            value = v;
            return {};
        }
        void return_void()
        {
        }
        void unhandled_exception()
        {
        }
    };
    promise_type *promise;
};

Counter count(int limit)
{
    for (int i = 0; i < limit; i++) {
        int square = i * i; // row
        co_yield square;
    }
}
