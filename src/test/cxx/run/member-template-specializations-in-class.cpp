/* [temp.expl.spec]/2 (CWG727), [temp.class.spec]/5: explicit and partial
   specializations of a member class template declared in its class, the
   explicit ones defined there or after it; the one a specialization
   matches is used. */
struct A {
    template <class T> struct C {
        static int value() { return 1; }
    };
    template <> struct C<int>;
    template <> struct C<long> {
        static int value() { return 2; }
    };
    template <class T> struct C<T *>;
    template <class T> struct C<T **> {
        static int value() { return 4; }
    };
};
template <> struct A::C<int> {
    static int value() { return 3; }
};
template <class T> struct A::C<T *> {
    static int value() { return 5; }
};
int main()
{
    if (A::C<char>::value() != 1 || A::C<long>::value() != 2)
        return 1;
    if (A::C<int>::value() != 3 || A::C<char **>::value() != 4)
        return 2;
    if (A::C<char *>::value() != 5)
        return 3;
    return 0;
}
