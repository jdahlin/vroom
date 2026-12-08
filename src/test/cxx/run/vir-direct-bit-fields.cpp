/* bit-fields read, assigned, incremented: neighbours kept, values
   truncated and extended as the field's type says */
struct S {
    unsigned a : 3;
    int b : 5;
    bool c : 1;
    unsigned d : 7;
    unsigned long long e : 32;
};
__attribute__((noinline)) void set(S &s, int v)
{
    s.a = v;
    s.b = v;
    s.c = v;
    s.d = v;
    s.e = v;
}
__attribute__((noinline)) int bump(S &s)
{
    int first = static_cast<int>(++s.a);
    int second = static_cast<int>(s.a++);
    int third = static_cast<int>(s.b += 20);
    return first * 100 + second * 10 + third;
}
__attribute__((noinline)) bool check(const S &s, int a, int b, int d)
{
    return s.a == static_cast<unsigned>(a) && s.b == b && s.c &&
           s.d == static_cast<unsigned>(d);
}
int main()
{
    static S s;
    set(s, 31);
    if (!check(s, 7, -1, 31) || s.e != 31)
        return 1;
    set(s, -1);
    if (s.e != 0xffffffffULL)
        return 2;
    s.a = 7;
    s.b = 1;
    return bump(s) != 0 * 100 + 0 * 10 + -11 || s.a != 1 || s.d != 127;
}
