// [temp.mem.class]/1, CWG591: a member class of a member class of a member
// class of a class template defined outside it, G<T>::B::C::D, instantiated
// for G<char>: the class found through each member class on the way.
template <typename T> struct G {
    struct B {
        struct C {
            struct D;
        };
    };
};
template <typename T> struct G<T>::B::C::D {
    int m;
    int get() { return m + static_cast<int>(sizeof(T)); }
};
int main()
{
    G<char>::B::C::D d;
    d.m = 41;
    if (d.get() != 42)
        return 1;
    G<double>::B::C::D e;
    e.m = 34;
    return e.get() == 42 ? 0 : 2;
}
