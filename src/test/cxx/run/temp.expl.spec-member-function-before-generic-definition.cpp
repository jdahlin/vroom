/* [temp.expl.spec]/7: an explicit specialization of a member function of a class template, defined before the template's own out-of-class definition of that member, is not instantiated from it (V8 SmallOrderedHashTableImpl<SmallOrderedNameDictionary>::FindEntry). */
struct A {}; struct B {};
template <class D> struct Impl {
  int FindEntry(int key);
};
template <>
int Impl<A>::FindEntry(int key) { return key + 1; }
template <class D>
int Impl<D>::FindEntry(int key) { return key + 2; }
int f() { Impl<A> a; Impl<B> b; return a.FindEntry(0) * 10 + b.FindEntry(0); }
int main() { return f() == 12 ? 0 : 1; }
