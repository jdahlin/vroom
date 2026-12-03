/* [basic.lookup.unqual]/7, [class.derived]: the base-specifier of a member
   class of a class template defined outside it finds the enclosing class's
   members (LLVM's IntervalMap<...>::iterator : public const_iterator) */
template <class K> class IM {
public:
  class const_iterator { public: int k = 2; };
  class iterator;
};
template <class K> class IM<K>::iterator : public const_iterator {
public:
  int get() const { return this->k + 1; }
};
struct P { int a; };
struct Q : P {};
int main() { IM<int>::iterator i; return i.get() == 3 ? 0 : 1; }
