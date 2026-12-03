// [class.friend]/6, [basic.def.odr]/1: a function defined in a friend
// declaration of a class template is one function per signature; with a
// signature that depends on the specialization each one defines its own
// (a same-signature one would be a redefinition, which is ill-formed).
struct B {
    int v = 3;
};

template <class T> struct A : B {
    friend int get(A &a) { return a.v; }
    friend int make(A *, T) { return 7; }
};

int main()
{
    A<int> a;
    A<char> c;
    if (get(a) != 3 || get(c) != 3)
        return 1;
    if (make(&a, 1) != 7 || make(&c, 1) != 7)
        return 2;
    return 0;
}
