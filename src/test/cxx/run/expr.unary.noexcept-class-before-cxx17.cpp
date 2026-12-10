/* [expr.unary.noexcept] before C++17: an operand that makes a class
   object is judged by its constructors' own specifications (libc++'s
   is_swappable in C++14) */
/* cxx-run-flags: -std=gnu++14 */
struct Plain { int x; };
struct Throwing { Throwing() {} Throwing(const Throwing &) noexcept {} };
struct Holder { Plain p; Throwing t; };
template <class T> T &&value() noexcept;
static_assert(noexcept(Plain()), "");
static_assert(!noexcept(Throwing()), "");
static_assert(noexcept(Throwing(value<Throwing &>())), "");
static_assert(!noexcept(Holder()), "");
static_assert(noexcept(Holder(value<const Holder &>())), "");
/* libc++'s swap: noexcept as moving and assigning its operand are */
template <class T>
void exchange(T &x, T &y) noexcept(noexcept(T(static_cast<T &&>(x))))
{
    T t(static_cast<T &&>(x));
    x = static_cast<T &&>(y);
    y = static_cast<T &&>(t);
}
static_assert(noexcept(exchange(value<Plain &>(), value<Plain &>())), "");
int main()
{
    Plain a{1}, b{2};
    exchange(a, b);
    return a.x != 2 || b.x != 1;
}
