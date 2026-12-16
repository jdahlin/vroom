// [temp.expl.spec]/1, /7: explicit specializations of a class template
// specialization's members of each kind, found by the declared name and type;
// the template's definitions that follow are not theirs.
int destroyed;
template <class T> struct A {
    int made;
    A() : made(9) {}
    A(int);
    ~A() { destroyed += 10; }
    operator T();
    template <class U> int h(U);
    template <class U> int h(U, U);
    int f();
    static int v;
};
template <> A<int>::A() : made(1) {}
template <> inline A<int>::A(int) : made(2) {}
template <> A<int>::~A() { destroyed++; }
template <> A<int>::operator int() { return 3; }
template <> template <> int A<int>::h<long>(long) { return 4; }
template <> template <> int A<int>::h(char, char) { return 5; }
template <> int A<int>::f() { return 6; }
template <> int A<int>::v = 7;
template <class T> A<T>::operator T() { return 'c'; }
template <class T> int A<T>::f() { return 8; }
// [temp.explicit]/3: a member conversion function, found by its type
template <class T> struct C {
    operator T() { return 10; }
};
template C<char>::operator char();
// [temp.expl.spec]/2 (CWG727): in the class
struct B {
    template <class T> int g() { return 1; }
    template <> int g<int>() { return 2; }
};
int main()
{
    {
        A<int> a, b(1);
        A<char> c;
        if (a.made != 1 || b.made != 2 || a != 3 || a.h<long>(1) != 4 ||
            a.h('a', 'b') != 5 || a.f() != 6 || A<int>::v != 7)
            return 1;
        if (c != 'c' || c.f() != 8 || c.made != 9)
            return 2;
    }
    if (destroyed != 12)
        return 3;
    B b;
    if (b.g<int>() != 2 || b.g<char>() != 1)
        return 4;
    return 0;
}
