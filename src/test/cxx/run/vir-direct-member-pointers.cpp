/* pointers to data members built directly: the member's offset, -1 when
   null ([abi:data-member-pointers]) */
struct S {
    int a, b;
};
typedef int S::*Member;
__attribute__((noinline)) Member choose(int which)
{
    if (which == 0)
        return &S::a;
    if (which == 1)
        return &S::b;
    return nullptr;
}
__attribute__((noinline)) int read(const S &s, Member m)
{
    if (!m)
        return -5;
    return s.*m;
}
__attribute__((noinline)) void write(S *s, Member m, int v)
{
    s->*m = v;
}
int main()
{
    S s = {3, 4};
    if (read(s, choose(0)) != 3 || read(s, choose(1)) != 4)
        return 1;
    if (read(s, choose(2)) != -5 || choose(0) == choose(1))
        return 2;
    write(&s, choose(1), 9);
    return s.b != 9;
}
