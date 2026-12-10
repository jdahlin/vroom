/* [temp.mem.class]/1: a member class of a member class of a class template
   defined outside it (A<T>::B::C), its base clause naming the template's
   parameter; declared by `struct C;` in the member class */
extern "C" int printf(const char *, ...);

template <class T> struct Base {
    T t;
};

template <class T> struct A {
    struct B {
        struct C;
        struct D;
        int i;
    };
};

A<long>::B earlier;

template <class T> struct A<T>::B::C : Base<T> {
    T twice() { return this->t * 2; }
};

template <class T> struct A<T>::B::D {
    T d[3];
};

int main()
{
    A<int>::B::C c;
    c.t = 4;
    A<long>::B::C l;
    l.t = 5;
    earlier.i = 1;
    printf("%d %ld %d %d\n", c.twice(), l.twice(), earlier.i,
           int(sizeof(A<char>::B::D)));
    return 0;
}
