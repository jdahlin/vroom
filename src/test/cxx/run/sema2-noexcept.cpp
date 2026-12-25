/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [except.spec] noexcept-specifiers as part of the function type
   ([dcl.fct]/8, mangled Do), the conversion of a pointer to a noexcept
   function to a pointer to a function ([conv.fctptr]) and noexcept(e)
   as a bool constant ([expr.unary.noexcept]).  The exit status is the
   number of wrong values */
int one() noexcept
{
    return 1;
}
int two() throw()
{
    return 2;
}
int three() noexcept(1 + 1 == 2)
{
    return 3;
}
int maybe(int x) noexcept(false)
{
    return x;
}
int call(int (*p)() noexcept)
{
    int (*kept)() noexcept = p;
    int (*plain)() = kept;
    return 2;
}
int call_any(int (*p)())
{
    return 3;
}
static_assert(noexcept(one()));
static_assert(!noexcept(maybe(1)));
static_assert(noexcept(noexcept(maybe(1))));
bool constant = noexcept(one() + two());
int quiet(int x) noexcept
{
    return x;
}
static_assert(!noexcept(quiet(maybe(1))));
static_assert(noexcept(quiet(1) + noexcept(maybe(2))));
static_assert(noexcept(noexcept(maybe(3))));
int main()
{
    int wrong = 0;
    wrong = wrong + (call(two) != 2);
    wrong = wrong + (call_any(three) != 3);
    wrong = wrong + (one() != 1);
    wrong = wrong + (constant != true);
    wrong = wrong + noexcept(maybe(4));
    wrong = wrong + (maybe(5) != 5);
    return wrong;
}
