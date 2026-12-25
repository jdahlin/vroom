/* cxx-run-flags: -std=c++17 -fsema2 */
// [temp.param]/15, [class.access]/8: a constructor template's default argument
// names a private member of its class; a trait that asks whether the class is
// constructible ([meta.unary.prop]/9, "in a context unrelated to T") finds it
struct S {
};
struct Other {
};
template <class T> T &&declval() noexcept;
template <class T> class Wrapper {
    static T *address(T &r) noexcept { return &r; }
    static void address(T &&) = delete;
    T *held;

  public:
    template <class U, class = decltype(Wrapper::address(declval<U>()))>
    Wrapper(U &&u) noexcept(noexcept(Wrapper::address(declval<U>())))
        : held(Wrapper::address(static_cast<U &&>(u)))
    {
    }
    T *get() const { return held; }
};
class Closed {
    Closed(int);
};
static_assert(__is_constructible(Wrapper<S>, S &));
static_assert(__is_nothrow_constructible(Wrapper<S>, S &));
static_assert(!__is_constructible(Wrapper<S>, S));
static_assert(!__is_constructible(Wrapper<S>, Other &));
static_assert(!__is_constructible(Closed, int));
int main()
{
    S s;
    Wrapper<S> w = s;
    return w.get() != &s;
}
