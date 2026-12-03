/* [temp.variadic]/5: a function parameter pack of a member of a class
   template specialization, expanding the class's pack, need not be the
   last parameter (googletest's ElemFromListImpl) */
template <unsigned long... I> struct sequence {};
template <unsigned long> struct ignore {
    ignore(...) {}
};
template <class> struct pick;
template <unsigned long... I> struct pick<sequence<I...>> {
    template <class R> static R apply(ignore<0 * I>..., R (*f)(), ...)
    {
        return f();
    }
};
static int seven() { return 7; }
int main()
{
    int r = pick<sequence<0, 1>>::apply(1, 2, &seven, 3);
    return r == 7 ? 0 : 1;
}
