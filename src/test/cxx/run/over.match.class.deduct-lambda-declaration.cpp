// [over.match.class.deduct]: a declaration C x(lambda) or C x{lambda} whose
// class is deduced: the lambda-expression has one closure type, in the
// deduction and in the initialization (libc++'s __scope_guard).
template <class F> struct guard {
    F f;
    explicit guard(F x)
        : f(x)
    {
    }
    ~guard()
    {
        f();
    }
};
template <class F, class G> struct both {
    F f;
    G g;
    int sum()
    {
        return f() + g();
    }
};
template <class F, class G> both(F, G) -> both<F, G>;

int count;

template <class T> void bump(T n)
{
    guard g([n] { count += sizeof(n); });
}

int main()
{
    int a = 1;
    {
        guard g([&] { a += 10; });
        guard h{[&] { a *= 2; }};
        guard i = guard([&] { a += 1; });
        if (a != 1)
            return 1;
    }
    if (a != 14)
        return 2;
    both b{[] { return 3; }, [a] { return a; }};
    if (b.sum() != 17)
        return 3;
    bump('c');
    bump(7L);
    if (count != 1 + (int)sizeof(long))
        return 4;
    return 0;
}
