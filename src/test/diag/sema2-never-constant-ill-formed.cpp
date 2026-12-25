/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]/6: a constexpr function no invocation of which is constant,
   as far as clang looks: no call is made, a parameter is no object, and what
   follows a failure reads no object of the function */
constexpr int one()
{
    return 1;
}
constexpr int after_a_call()
{
    one();
    int zero = 0;
    return 1 / zero;
}
constexpr int alone()
{
    int zero = 0;
    return 1 / zero;
}
constexpr int of_a_parameter(int p)
{
    int copy = p;
    int zero = 0;
    return copy / zero;
}
int run_time();
constexpr int calls_after(int p)
{
    p = one();
    return run_time();
}
constexpr void set(int &n)
{
    n = 1;
}
constexpr int right_of_a_comma()
{
    int zero = 0;
    return 100 / (set(zero), 0);
}
struct Plain {
    Plain();
    constexpr Plain(int)
    {
    }
};
struct Second : Plain {
    Plain other;
    constexpr Second() : Plain(1), other()
    {
    }
};
constexpr int without_increment()
{
    for (;; undeclared++)
        ;
    return 1;
}

/* [lex.string]/9: two evaluations of one string-literal */
constexpr const char *text()
{
    return "text";
}
constexpr bool compared = text() == text();
constexpr const char *kept = text();
static_assert(kept == kept);
static_assert(kept + 1 == &kept[1]);
constexpr bool with_another = kept == text();

/* an array left without a bound is no second error */
int unbounded[] = {undeclared()};
int size_of_it = sizeof(unbounded);
int missing[];
int size_of_missing = sizeof(missing);

/* [enum.udecl]: in the order written, of the instantiation too */
enum class Colour { red };
struct Named {
    enum { red };
};
template <class Base> struct Later : Base {
    using enum Colour;
    using Base::red;
};
Later<Named> later;
template <class T> int variable = T();
using enum variable<int>;

struct ByValue {
    ByValue &operator=(ByValue) const = default;
};
namespace Misplaced [[deprecated]]
{
int member;
}
