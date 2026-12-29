// __builtin_expect and [[likely]]/[[unlikely]] on an if's substatements mark
// the block seldom reached, before inlining and in a template's instances too;
// a call there is not replaced by a body larger than the call.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only
// COUNT: _Z9attributei: cold: 1
// COUNT: _Z9otherwisei: cold: 1
// COUNT: _Z8expectedi: cold: 1
// COUNT: _Z7negatedi: cold: 1
// COUNT: _Z6unsaidi: cold: 0
// COUNT: _Z5callsi: call @_Z5largei: 1
void slow();
int other(int);

inline int large(int x)
{
    return other(x) + other(x + 1) * other(x + 2) - other(x * 3);
}

template <class T> int instance(T x)
{
    if (x > 3) [[unlikely]]
        slow();
    return x;
}

int attribute(int x)
{
    return instance(x);
}

int otherwise(int x)
{
    if (x > 3) {
        slow();
        return 5;
    } else [[likely]] {
        return x;
    }
}

int expected(int x)
{
    if (__builtin_expect(!!(x > 3), 0))
        slow();
    return other(x);
}

int negated(int x)
{
    if (!__builtin_expect(x > 3, 1))
        slow();
    return other(x);
}

int unsaid(int x)
{
    if (x > 3)
        slow();
    return other(x);
}

int calls(int x)
{
    if (__builtin_expect(x > 3, 0))
        return large(x);
    return x;
}
