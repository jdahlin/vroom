/* [temp.local]/1, [class.member.lookup]/6: the injected-class-names of two
   specializations of one template, found through two private bases of a
   member class of a class template, name the template; a typedef of a
   specialization in it is well-formed (libstdc++'s _Sp_counted_deleter). */
template <class T> struct E {
    T v;
};
template <class D> class C {
    class I : E<D>, E<int> {
        typedef E<char> AB;
    public:
        AB a;
    };
    I i;
public:
    unsigned long size() { return sizeof(I); }
};

int main()
{
    C<long long> c; /* (long is 4 bytes on Windows) */
    return c.size() == 16 ? 0 : 1;
}
