/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [impl.clang] __builtin_expect (both arguments evaluated, the
   first the value), __builtin_addressof (the built-in &, past an overload),
   __builtin_constant_p (its operand unevaluated) and __builtin_alloca (a
   block each, of the function's lifetime).  The exit status is the number
   of wrong values */
static_assert(__builtin_expect(1, 0) == 1);
static_assert(__builtin_constant_p(__builtin_expect(3, 0)));
static_assert(noexcept(__builtin_expect(1, 0)));
static_assert(noexcept(__builtin_alloca(1)));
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
    wrong += __builtin_constant_p(local) != 0;
    wrong += __builtin_constant_p(three) != 1;
    wrong += __builtin_constant_p("text") != 1;
    wrong += counted != 0;
    void *a = __builtin_alloca(sizeof(int) * 4);
    void *b = __builtin_alloca(sizeof(int) * 4);
    wrong += a == b;
    return wrong;
}
