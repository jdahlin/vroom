/* A member found by member access or a qualified name is never a template
   parameter's name of a specialization ([temp.local]): T<1>'s n is its base's
   member.  vcc found the parameter, and reported &(t.*p) == &t.n as taking the
   address of no lvalue. */
extern "C" int printf(const char *, ...);

template <int n> struct T : T<n - 1> {};
template <> struct T<0> {
    int n;
};

T<17> t17;

int main()
{
    int T<10>::*deep = &T<0>::n;
    int *q = &(t17.*deep);
    T<3> t;
    t.n = 5;
    int *p = &t.n;
    *q = 8;
    printf("%d %d %d\n", *p, t.T<1>::n, t17.n);
    return 0;
}
