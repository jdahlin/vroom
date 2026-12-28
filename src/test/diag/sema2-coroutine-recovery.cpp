/* diag-vxx-flags: -ferror-limit=0 -std=c++20 -fexceptions -fsyntax-only */
/* [dcl.fct.def.coroutine], [expr.await]: what a coroutine's promise lacks is
   said where the function is defined, and its body is analysed all the same */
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
    void return_value(int);
};
struct plain : promise<plain> {};
using task = made<plain>;

/* the suspend point fails and the co_yield does too */
struct no_initial {
    made<no_initial> get_return_object();
};
made<no_initial> no_suspend_point()
{
    co_yield 0;
}

/* a return statement is reported once the body is known to be a
   coroutine's, whichever comes first; an operand in error makes none */
task return_first(bool b)
{
    if (b)
        return 0;
    co_return "";
}
void no_coroutine()
{
    co_yield undeclared;
    return;
}
template <class T> task return_in_template(T v)
{
    co_await v;
    return {};
}
template task return_in_template(long);

/* both of what the handler and the body's end call */
struct hidden {
  private:
    void return_void();
};
struct two_errors : hidden {
    made<two_errors> get_return_object();
    always initial_suspend();
    always final_suspend() noexcept;
    void unhandled_exception() __attribute__((unavailable));
};
made<two_errors> calls_both()
{
    co_await always{};
}

/* a data member is called */
struct number : promise<number> {
    int await_transform;
};
made<number> calls_number()
{
    co_await always{};
}

struct not_static : promise<not_static> {
    made<not_static> get_return_object_on_allocation_failure();
};
made<not_static> no_object()
{
    co_return 1;
}

struct bad_suspend : always {
    char await_suspend(std::coroutine_handle<>);
};
template <class T> struct suspends : always {
    T await_suspend(std::coroutine_handle<>);
};
task suspends_badly()
{
    co_await bad_suspend{};
    co_await suspends<bool &>{};
    co_return 0;
}

/* the parameters' copies, each */
template <int I> struct uncopied {
    uncopied(const uncopied &) = delete;
};
template <class T, class U> task copies(T, U)
{
    co_return 42;
}
template task copies(uncopied<0>, uncopied<1>);

/* [temp.dep.candidate] */
namespace late
{
struct a {};
template <class T> struct s {
    task m()
    {
        co_await typename T::type{};
        co_return 1;
    }
};
} // namespace late
struct names_a {
    using type = late::a;
};
always operator co_await(late::a);
template struct late::s<names_a>;

task default_arguments()
{
    void declared(int x = co_await always{});
    auto closure = [](int x = ((co_yield 0), 1)) {};
}

/* a member's failed static_assert names the explicit instantiation */
template <class T> struct asserts {
    void f()
    {
        static_assert(sizeof(T) == 1);
    }
};
template struct asserts<int>;
