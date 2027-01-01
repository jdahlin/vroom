/* cxx-run-flags: -std=c++20 */
/* sema: [impl.clang] __builtin_expect (both arguments evaluated, the
   first the value), __builtin_addressof (the built-in &, past an overload),
   __builtin_constant_p (its operand unevaluated) and __builtin_alloca (a
   block each, of the function's lifetime).  The exit status is the number
   of wrong values */
static_assert(__builtin_expect(1, 0) == 1);
static_assert(__builtin_constant_p(__builtin_expect(3, 0)));
static_assert(noexcept(__builtin_expect(1, 0)));
static_assert(noexcept(__builtin_alloca(1)));
constexpr int known(int x)
{
    return __builtin_constant_p(x);
}
static_assert(known(42) == 1);
constexpr int skipped(int x)
{
    return __builtin_constant_p(false && ++x);
}
static_assert(skipped(3) == 1);
/* (a write it reaches: 0, and x as it was) */
constexpr int reached(int x)
{
    int known = __builtin_constant_p(++x);
    return 10 * x + known;
}
static_assert(reached(3) == 30);
int may_throw();
int no_throw() noexcept;
static_assert(!noexcept(__builtin_constant_p(may_throw())));
static_assert(noexcept(__builtin_constant_p(no_throw())));
template <int N> constexpr int probed()
{
    return __builtin_constant_p(N);
}
static_assert(probed<3>() == 1);
int overload(int *)
{
    return 1;
}
int overload(int)
{
    return 0;
}
int counted;
int count()
{
    counted = counted + 1;
    return counted;
}
struct Guarded {
    int value;
    int *operator&()
    {
        return &counted;
    }
};
constexpr int three = 3;
template <class T> long expected(T x)
{
    return __builtin_expect(x, 0);
}
int main()
{
    int wrong = 0;
    int first = 0;
    int second = 0;
    wrong += __builtin_expect(++first, ++second + 10) != 1;
    wrong += first != 1;
    wrong += second != 1;
    wrong += expected('a') != 'a';
    Guarded g;
    g.value = 7;
    Guarded *p = __builtin_addressof(g);
    wrong += p->value != 7;
    int local = 0;
    wrong += __builtin_constant_p(count()) != 0;
    /* (the optimizer knows the value of a local variable) */
    wrong += __builtin_constant_p(*(volatile int *)&local) != 0;
    wrong += __builtin_constant_p(three) != 1;
    wrong += __builtin_constant_p("text") != 1;
    wrong += counted != 0;
    volatile int runtime = 1;
    wrong += known(runtime) != 0;
    wrong += overload(__builtin_constant_p(*(volatile int *)&local)) != 0;
    wrong += overload(0) != 0;
    void *a = __builtin_alloca(sizeof(int) * 4);
    void *b = __builtin_alloca(sizeof(int) * 4);
    wrong += a == b;
    return wrong;
}
