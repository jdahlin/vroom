/* [temp.mem], [temp.static]/1, [temp.class.spec.mfunc], [temp.expl.spec]/16:
   member templates and member variable templates defined outside their class
   template, and a member class template specialized for one specialization */
extern "C" int printf(const char *, ...);

template <class T> struct A {
    template <class U> static int v;
    template <class U> struct B {
        int f() { return 1; }
    };
    template <class U> struct B<U *> {
        int f() { return 3; }
    };
};
template <class T> template <class U> int A<T>::v = sizeof(T) + sizeof(U);
template <class T>
template <class U>
int A<T>::v<U *> = 30 + sizeof(T);
template <>
template <class U>
struct A<int>::B {
    int f() { return 2; }
};

template <class T> struct C {
    int n = 0;
    C() {}
    ~C() {}
    template <class U> C(U);
    template <class U> operator U *();
};
/* (the class also has a constructor that is no template) */
template <class T> template <class U> C<T>::C(U u) : n(sizeof(T) + sizeof(u)) {}
template <class T> template <class U> C<T>::operator U *()
{
    static U x = sizeof(U);
    return &x;
}

int main()
{
    printf("%d %d\n", A<int>::v<char>, A<int>::v<int *>);
    A<int>::B<char> b;
    A<char>::B<char> c;
    A<int>::B<char *> d;
    A<char>::B<char *> e;
    printf("%d %d %d %d\n", b.f(), c.f(), d.f(), e.f());
    C<char> made(1);
    C<char> plain;
    int *p = made;
    printf("%d %d %d\n", made.n, plain.n, *p);
}
