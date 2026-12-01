template <class C, class A, class B> inline const bool tc_v = false;
template <class T> struct S {};
template <class C, class T> inline const bool tc_v<C, T *, S<T> > = true;
static_assert(tc_v<int, char *, S<char> >);
