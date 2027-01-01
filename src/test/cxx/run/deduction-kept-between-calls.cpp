/* A call's template argument deduction is kept for the next call with the same
   arguments.  Not when a default template argument has a lambda-expression,
   whose type is another each time ([expr.prim.lambda.closure]/1); and one that
   failed is asked again after a redeclaration that can make it succeed. */
template <class T, class Tag = decltype([] {})> int &counter(T)
{
    static int n;
    return n;
}

template <class T, class U> int defaulted(T);
char defaulted(...);
static_assert(sizeof(defaulted(1)) == 1);
template <class T, class U = int> int defaulted(T);
static_assert(sizeof(defaulted(1)) == sizeof(int));

struct Limits {
    static const int size;
};
struct User {
    int get();
};
template <class T, int N = T::size> int count(T *)
{
    return N;
}
template <class T>
concept Counted = requires(T *t) { count(t); };
static_assert(!Counted<Limits>);
const int Limits::size = 4;
int User::get()
{
    return count((Limits *)0);
}

extern const int bound;
template <class T, int N = bound> int constant(T);
char constant(...);
static_assert(sizeof(constant(1)) == 1);
const int bound = 3;
static_assert(sizeof(constant(1)) == sizeof(int));

template <class T> constexpr T later();
template <class T, int N = later<T>()> int evaluated(T);
char evaluated(...);
static_assert(sizeof(evaluated(1)) == 1);
template <class T> constexpr T later()
{
    return 7;
}
static_assert(sizeof(evaluated(1)) == sizeof(int));

namespace nominated
{
struct Argument {
};
} // namespace nominated
namespace functions
{
int found(nominated::Argument);
}
template <class T, class = decltype(found(T()))> int looked_up(T);
char looked_up(...);
static_assert(sizeof(looked_up(nominated::Argument())) == 1);
namespace nominated
{
using functions::found;
}
static_assert(sizeof(looked_up(nominated::Argument())) == sizeof(int));

int main()
{
    counter(1)++;
    counter(1)++;
    if (counter(1) != 0)
        return 1;
    return User().get() == 4 ? 0 : 2;
}
