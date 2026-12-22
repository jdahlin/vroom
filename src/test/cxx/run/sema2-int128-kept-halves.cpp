// std: c++20
/* cxx-run-flags: -fsema2 */
/* [basic.fundamental]: both words of a 128-bit constant survive what is
   evaluated between a value and its use: another wide operand, a
   destructor, a statement, an assignment's right side */
typedef __int128 I;

constexpr I big(int n)
{
    return (I)n << 100;
}

struct Clobber {
    I *to;
    constexpr ~Clobber()
    {
        *to = big(9);
    }
};

constexpr I returned()
{
    I other = 0;
    Clobber clobber{&other};
    return big(3) + 1;
}

constexpr I after(I value)
{
    I scratch = big(7);
    I old = value++;
    value += (scratch = big(2), big(1));
    return old + value + scratch;
}

constexpr I chosen(I value)
{
    return value ?: big(5);
}

constexpr bool sum_overflows(I a, I b)
{
    I out = 0;
    return __builtin_add_overflow(a, b, &out) || out != a + b;
}

struct Copied {
    I a[2];
    int n;
};

constexpr I copied()
{
    Copied from = {{big(1), big(2)}, 7};
    Copied to = from;
    from.a[1] = 0;
    return to.a[1] + to.n;
}

constexpr I stated()
{
    return ({
        I x = big(8);
        Clobber clobber{&x};
        big(4) + 2;
    });
}

static_assert(returned() == big(3) + 1);
static_assert(after(big(4)) == big(4) + (big(4) + 1 + big(1)) + big(2));
static_assert(chosen(big(6)) == big(6) && chosen(0) == big(5));
static_assert(!sum_overflows(big(1), big(2)));
static_assert(copied() == big(2) + 7);
static_assert(stated() == big(4) + 2);

int main()
{
    constexpr I value = returned();
    return value != big(3) + 1;
}
