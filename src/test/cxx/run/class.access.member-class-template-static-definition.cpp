// [class.access]/6, /7 and [temp.static]/1: the static data member of a
// private member class template, defined outside the class through
// A::S<T>::m: the declarator-id's names have the access of A, and the
// definition (with its use) is analysed.
class A {
    template <typename T> struct TypeId {
        static char Id;
    };
    template <typename T> struct S {
        static int v;
        int f();
    };

public:
    static int ids() { return &TypeId<int>::Id != &TypeId<long>::Id; }
    static int value() { return S<int>::v + S<char>::v; }
    static int through() { return S<int>().f(); }
};

template <typename T> char A::TypeId<T>::Id = 1;
template <typename T> int A::S<T>::v = 2;
template <typename T> int A::S<T>::f() { return v + 1; }

int main()
{
    if (!A::ids())
        return 1;
    if (A::value() != 4)
        return 2;
    if (A::through() != 3)
        return 3;
    return 0;
}
