/* [temp.mem]/1, [class.derived]: member classes of a class template defined
   outside it, one the other's base (LLVM's IntervalMap const_iterator and
   iterator) */
template <class K> class IM {
public:
  class const_iterator;
  class iterator;
};
template <class K> class IM<K>::const_iterator { public: int k = 2; };
template <class K> class IM<K>::iterator : public const_iterator {
public:
  int get() const { return this->k + 1; }
};
int main() { IM<int>::iterator i; return i.get() == 3 ? 0 : 1; }
