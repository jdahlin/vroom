/* [temp.expl.spec]/3 (CWG727): an explicit specialization declared in the
   class of its template, a member function template's and a member variable
   template's */
extern "C" int printf(const char *, ...);

struct S {
    template <class T> static int f(T)
    {
        return 1;
    }
    template <> int f<int>(int);
    template <> int f<char>(char)
    {
        return 3;
    }
    template <class T> static constexpr int v = 10;
    template <> constexpr int v<int> = 20;
    template <class T> static const int w;
    template <> const int w<char>;
};
template <> int S::f<int>(int)
{
    return 2;
}
template <class T> const int S::w = 30;
template <> const int S::w<char> = 40;

static_assert(S::v<int> == 20 && S::v<char> == 10);

int main()
{
    printf("%d %d %d %d %d\n", S::f(1), S::f('a'), S::f(1.0), S::w<int>,
           S::w<char>);
    return 0;
}
