/* Microsoft, "ARM64 ABI conventions", return values: the address for a class
 * that is no C++14 aggregate comes in x0, after `this` for a member function,
 * and is returned in x0; for a large aggregate it comes in x8.  A variadic
 * function's float parameter is in a general register.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?made@@YA?AVPrivate@@_J@Z": \tstr\tx1, \[x0\]\n
 * MATCH: "?large@@YA?AULarge@@_J@Z": \t(str|stp)\tx0, .*\[x8
 * MATCH: "?member@S@@QEAA?AULarge@@_J@Z": \t(str|stp)\tx2, .*\[x1
 * MATCH: "?member@S@@QEAA?AULarge@@_J@Z": \tmov\tx0, x1\n
 * MATCH: "?variadic@@YAMMZZ": \.inst\t0x1e270000\n
 */
class Private
{
  public:
    Private(long long v) : value(v)
    {
    }

  private:
    long long value;
};
struct Large {
    long long a, b, c;
};
struct S {
    Large member(long long);
};
Private made(long long v)
{
    return Private(v);
}
Large large(long long v)
{
    return {v, v, v};
}
Large S::member(long long v)
{
    return {v, v, v};
}
float variadic(float f, ...)
{
    return f;
}
