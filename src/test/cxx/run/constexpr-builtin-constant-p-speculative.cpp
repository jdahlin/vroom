// [ext:gnu_library_builtins] __builtin_constant_p's operand is evaluated
// speculatively (clang): it may modify only what it made, its temporaries
// are destroyed within it, and an arithmetic operand that is no constant
// gives 0, in constant evaluation too.
constexpr int mutate()
{
    int n = 1;
    int m = __builtin_constant_p(++n);
    return n * 10 + m;
}
static_assert(mutate() == 10, "");
constexpr int own()
{
    return __builtin_constant_p([] {
        int k = 1;
        return ++k;
    }());
}
static_assert(own() == 1, "");
struct Opaque {
    constexpr Opaque() {}
    ~Opaque();
};
Opaque::~Opaque() {}
static_assert(!__builtin_constant_p((Opaque{}, 123)), "");
// (the operand is folded: a pointer converted to an integer is kept there,
// and is no constant expression elsewhere, [expr.const]/5.15)
template <class T> constexpr bool folds(T t)
{
    return __builtin_constant_p(((void)(__INTPTR_TYPE__)&t, t));
}
static_assert(folds(1) && folds(1.0), "");
// a pointer: null or a string literal's start is constant, another not
int x;
static_assert(__builtin_constant_p(nullptr), "");
static_assert(__builtin_constant_p(static_cast<int *>(nullptr)), "");
static_assert(__builtin_constant_p("foo"), "");
static_assert(!__builtin_constant_p(&x), "");
// the arm a __builtin_constant_p condition chooses is folded: a pointer
// converted to an integer keeps its address there, and the reverse
constexpr __INTPTR_TYPE__ ptr_to_int(const void *p)
{
    return __builtin_constant_p(1) ? (__INTPTR_TYPE__)p : (__INTPTR_TYPE__)p;
}
constexpr int *int_to_ptr(__INTPTR_TYPE__ n)
{
    return __builtin_constant_p(1) ? (int *)n : (int *)n;
}
static_assert(__builtin_constant_p(ptr_to_int("foo")), "");
static_assert(!__builtin_constant_p(ptr_to_int(&x)), "");
static_assert(__builtin_constant_p(int_to_ptr(123)), "");

int main(int argc, char **)
{
    if (mutate() != 10 || own() != 1)
        return 1;
    return argc - 1;
}
