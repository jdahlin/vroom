/* [temp.explicit]/10, [impl.clang]: an explicit instantiation definition of
   a class template with a virtual base defines the complete object
   constructors (C1) and, with its constructors excluded from explicit
   instantiation (libc++'s _LIBCPP_HIDE_FROM_ABI), still the virtual table
   and the implicit virtual destructor.  -O0 symbols = clang's. */
template <class T> struct B {
  virtual ~B();
  B() {}
  int d;
};
template <class T> B<T>::~B() {}
template <class T> struct V : virtual B<T> {
  V(int) {}
  virtual ~V();
};
template <class T> V<T>::~V() {}
template <class T> struct M {
  ~M() {}
};
template <class T> struct D : V<T> {
  M<T> m;
  __attribute__((__exclude_from_explicit_instantiation__)) D() : V<T>(1) {}
};
extern template struct D<char>;
extern template struct V<char>;
template struct V<char>;
template struct D<char>;

int main()
{
  D<char> d;
  V<char> *v = &d;
  return v ? 0 : 1;
}
