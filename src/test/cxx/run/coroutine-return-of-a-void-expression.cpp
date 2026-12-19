/* cxx-run-flags: -std=c++20 */
/* [stmt.return.coroutine]/2: "If the operand is a void expression, it is
   evaluated as a discarded-value expression followed by a call to
   p.return_void()" (Boost.Cobalt's task: co_return co_await initiate...) */
namespace std {
template <class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> { void *frame; };
template <class P> struct coroutine_handle {
    void *frame;
    operator coroutine_handle<void>() const { return {frame}; }
};
struct suspend_never {
    bool await_ready() const noexcept { return true; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
}

static int effects = 0;
static int returned = 0;

struct task {
    struct promise_type {
        task get_return_object()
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
            returned++;
        }
        void unhandled_exception()
        {
        }
    };
};

static void note()
{
    effects += 10;
}

task one()
{
    co_return note();
}

task two()
{
    co_return (void)(effects += 1);
}

int main()
{
    one();
    two();
    return effects == 11 && returned == 2 ? 0 : 1;
}
