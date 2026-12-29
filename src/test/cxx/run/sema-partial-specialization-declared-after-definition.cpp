/* cxx-run-flags: -std=c++20 */
/* [temp.class.spec]/1, [basic.def.odr]/1: a partial specialization declared
   again after its definition is the same one, not a second definition
   (Boost.Intrusive's pointer_traits<T *>). */
template <class T> struct P;
template <class T> struct P<T *> {
    typedef T type;
};
template <class T> struct P;
template <class T> struct P<T *>;

int main()
{
    P<int *>::type v = 0;
    return v;
}
