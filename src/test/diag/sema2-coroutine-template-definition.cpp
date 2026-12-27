/* diag-vxx-flags: -std=c++20 -fexceptions -fsyntax-only */
/* [temp.res]/8, [dcl.fct.def.coroutine]: what a promise that does not depend
   lacks is said where the template is defined, once; [dcl.link]/6: a
   coroutine whose promise lacks something conflicts with no function */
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

struct always {
    bool await_ready() noexcept;
    void await_suspend(std::coroutine_handle<>) noexcept;
    void await_resume() noexcept;
};
template <class P> struct made {
    using promise_type = P;
};
template <class P> struct promise {
    made<P> get_return_object();
    always initial_suspend();
    always final_suspend() noexcept;
    void unhandled_exception();
};
struct nothing : promise<nothing> {
    void return_void();
};
struct number : promise<number> {
    void return_value(int);
};
struct both : promise<both> {
    void return_void();
    void return_value(int);
};
struct throwing : promise<throwing> {
    always final_suspend();
    void return_void();
};
struct pinned {
    pinned(pinned &&) = delete;
};

template <class T> made<both> two()
{
    co_return;
}
template <class T> made<throwing> throws()
{
    co_return;
}
template <class T> made<nothing> no_value()
{
    co_return 1;
}
template <class T> made<number> no_void()
{
    co_return;
}
template <class T> made<nothing> moves(pinned)
{
    co_return;
}
template <class T> made<number> fine()
{
    co_return sizeof(T);
}
template <class T> made<number> fine(T t)
{
    co_return t;
}
template <class T> auto never_instantiated(T t)
{
    co_await t;
}
template <class T> struct member {
    made<nothing> no_value()
    {
        co_return 1;
    }
};
void uses()
{
    no_value<int>();
    no_void<int>();
    fine<int>();
    fine(1);
    member<int>().no_value();
}

made<nothing> copied(const pinned)
{
    co_return;
}

struct first {};
struct second {};
struct no_object {
    void get_return_object();
    always initial_suspend();
    always final_suspend() noexcept;
    void return_void();
    void unhandled_exception();
};
template <> struct std::coroutine_traits<int, first> {
    using promise_type = no_object;
};
extern "C" int linked(first)
{
    co_return;
}
extern "C" int linked(second)
{
    return 0;
}

auto lambda = [](pinned)
    -> made<nothing> {
    co_return;
};
