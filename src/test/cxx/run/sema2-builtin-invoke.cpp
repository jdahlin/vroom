/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [func.require]/1: __builtin_invoke of a member function and a data
   member through an object, a derived object, a pointer and a
   reference_wrapper; of a function, a function pointer and a function
   object; the value category is the argument's; in a template and in a
   requires-expression */
namespace std
{
template <class T> class reference_wrapper
{
    T *held;

  public:
    reference_wrapper(T &x) : held(&x)
    {
    }
    operator T &() const
    {
        return *held;
    }
    T &get() const
    {
        return *held;
    }
};
} // namespace std

struct Base {
    int value = 7;
    int add(int x)
    {
        return value + x;
    }
    int which() &&
    {
        return 2;
    }
};
struct Derived : Base {
};
struct Times {
    int by;
    int operator()(int x) const
    {
        return by * x;
    }
};
static int twice(int x)
{
    return 2 * x;
}

template <class F, class... A> int forwarded(F f, A &&...a)
{
    return __builtin_invoke(f, static_cast<A &&>(a)...);
}
template <class F, class... A>
concept invocable = requires(F f, A... a) { __builtin_invoke(f, a...); };
static_assert(invocable<int (*)(int), int>);
static_assert(!invocable<int (*)(int)>);
static_assert(!invocable<int Base::*, int>);

int main()
{
    Derived d;
    std::reference_wrapper<Derived> wrapped(d);
    int sum = __builtin_invoke(&Base::add, d, 1);
    sum += __builtin_invoke(&Base::add, &d, 2);
    sum += __builtin_invoke(&Base::add, wrapped, 3);
    sum += __builtin_invoke(&Base::value, d);
    __builtin_invoke(&Base::value, wrapped) = 9;
    sum += d.value;
    sum += __builtin_invoke(&Base::which, static_cast<Derived &&>(d));
    sum += __builtin_invoke(twice, 4) + __builtin_invoke(&twice, 5);
    sum += __builtin_invoke(Times{3}, 6);
    sum += forwarded(&Base::add, d, 1) + forwarded(twice, 2);
    /* 8+9+10+7+9+2+8+10+18+10+4 */
    return sum - 95;
}
