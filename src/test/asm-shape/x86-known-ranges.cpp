/* Checks that cannot fail leave no code: a bool in memory is 0 or 1, what is
 * taken from a number that is not less is below it, and a choice between
 * constants is one of them.  Where one of these does not hold, the check stays.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z4flagRK5Flags: cmp|call: 0
 * COUNT: _Z7shorterm: call: 0
 * COUNT: _Z6behindm: call: 0
 * COUNT: _Z6chosenb: cmp|call: 0
 * COUNT: _Z5bytesRK5Bytes: call: 1
 * COUNT: _Z10unchecked1m: call: 1
 * COUNT: _Z6eitherbb: call: 1
 * COUNT: _Z8changingRVKb: call: 1
 */
[[noreturn]] void bad();
struct Flags {
    bool a, b;
};
struct Bytes {
    unsigned char a, b;
};
using Size = unsigned long;
Size flag(const Flags &f)
{
    Size at = Size{f.a} | Size{f.b} << 1;
    if (at > 4)
        bad();
    return at;
}
Size bytes(const Bytes &f)
{
    Size at = Size{f.a} | Size{f.b} << 1;
    if (at > 4)
        bad();
    return at;
}
Size shorter(Size n)
{
    if (n < 4)
        return 0;
    if (n - 3 > n)
        bad();
    return n - 3;
}
Size behind(Size n)
{
    if (n == 0)
        return 0;
    if (1 > n)
        bad();
    return n - 1;
}
Size unchecked1(Size n)
{
    if (n < 2)
        return 0;
    if (n - 3 > n)
        bad();
    return n - 3;
}
Size chosen(bool b)
{
    Size n = b ? 11 : 10;
    if (n < 2)
        bad();
    return n;
}
Size either(bool b, bool c)
{
    Size n = b ? 11 : 1;
    if (n < 2 && c)
        bad();
    return n;
}
Size changing(const volatile bool &f)
{
    Size at = f;
    if (at > 4)
        bad();
    return at;
}
