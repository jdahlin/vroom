/* [temp.class.spec]/1: a partial specialization declared by a qualified
   name, defined later, is the one a matching specialization uses. */
namespace N {
template <class T> struct C {
    int value() { return 1; }
};
}
template <class T> struct N::C<T *>;
template <class T> struct N::C<T *> {
    int value() { return 2; }
};
int main()
{
    N::C<int> a;
    N::C<int *> b;
    if (a.value() != 1 || b.value() != 2)
        return 1;
    return 0;
}
