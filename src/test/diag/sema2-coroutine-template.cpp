/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.def.coroutine]: a template's coroutine finds its promise in each
   instantiation, where what is wrong with it is said */
namespace std
{
template <class R, class... A> struct coroutine_traits {
    using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle {
    static coroutine_handle from_address(void *) noexcept;
};
template <> struct coroutine_handle<void> {
    static coroutine_handle from_address(void *) noexcept;
    template <class P> coroutine_handle(coroutine_handle<P>);
};
} // namespace std

struct never {
    bool await_ready() noexcept;
    void await_suspend(std::coroutine_handle<>) noexcept;
    void await_resume() noexcept;
};
struct task {
    struct promise_type {
        task get_return_object();
        never initial_suspend();
        never final_suspend() noexcept;
        void unhandled_exception();
        void return_value(int);
        never yield_value(int);
    };
};
struct throwing {
    struct promise_type {
        throwing get_return_object();
        never initial_suspend();
        never final_suspend();
        void unhandled_exception();
        void return_void();
    };
};

template <class T> task fine(T value)
{
    co_await never{};
    co_yield value;
    co_return value;
}
template <class T> task awaits(T value)
{
    co_await value;
    co_return 1;
}
template <class T> throwing suspends(T)
{
    co_return;
}
template <class T> task returns(T value)
{
    co_return 1;
    return {};
}
template <class T> void none(T)
{
    co_return;
}
void use()
{
    fine(1);
    awaits(never{});
    awaits(1);
    suspends(1);
    auto generic = [](auto value) -> task { co_return value; };
    generic(1);
    generic("");
    none(1);
}
