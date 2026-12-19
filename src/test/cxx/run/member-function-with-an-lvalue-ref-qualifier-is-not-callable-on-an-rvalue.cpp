/* [over.match.funcs]/4-5: a lone member function declared with & does not take
   an rvalue object, one declared with && no lvalue (Boost.Cobalt's
   interruptible concept: an rvalue promise is not interrupted) */
struct lvalue_only {
    void f() &;
    void c() const &;
};
struct rvalue_only {
    void f() &&;
};
template <class T>
concept calls_f = requires(T &&t) { static_cast<T &&>(t).f(); };
template <class T>
concept calls_c = requires(T &&t) { static_cast<T &&>(t).c(); };

static_assert(!calls_f<lvalue_only>);
static_assert(!calls_f<lvalue_only &&>);
static_assert(calls_f<lvalue_only &>);
static_assert(calls_c<lvalue_only>);
static_assert(calls_f<rvalue_only>);
static_assert(!calls_f<rvalue_only &>);

int main()
{
    return 0;
}
