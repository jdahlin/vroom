/* [temp.mem]/1: a member template's specialization for arguments that do not
   depend, named in its class template: each instantiation of the class has
   its own.  [temp.res]/8: a static_assert of a class template is evaluated
   with each specialization's arguments. */
extern "C" int printf(const char *, ...);

template <class T, unsigned N> struct View {
    static_assert(sizeof(T) * N < 1000, "too large");
    T *p;
};
template <class U> struct Outer {
    template <class T, bool B> struct X {
        static const int v = sizeof(U);
        enum { e = 10 * sizeof(U) };
        static_assert(sizeof(U) + sizeof(T) > 1);
    };
    template <class T> struct X<T, true> {
        static const int v = 2 + sizeof(U);
        enum { e = 100 * sizeof(U) };
    };
    template <unsigned N> static int set(const View<int, N> &, int)
    {
        return N + sizeof(U);
    }
    static int f()
    {
        View<int, 3> view{};
        return X<int, true>::v * 10 + X<int, false>::v + set(view, 0);
    }
    static int g()
    {
        return X<int, true>::e + X<int, false>::e;
    }
};
int main()
{
    printf("%d %d %d %d\n", Outer<char>::f(), Outer<int>::f(),
           Outer<char>::g(), Outer<int>::g());
}
