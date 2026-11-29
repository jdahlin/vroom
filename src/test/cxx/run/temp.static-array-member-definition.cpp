// [temp.static]/1, [temp.inst]/3: the out-of-class definition of a const array
// static data member of unknown bound, S<T>::m[] = {...}, of a class template;
// a const array is defined with the class (its cv-qualifiers are its
// elements', [basic.type.qualifier]/3), so sizeof of it is known.
typedef decltype(sizeof 0) size_t;
struct Info { int a; char b; };
template <typename T> struct P {
  static const Info Ops[];
  static const size_t NumOps;
  static int first() { return Ops[1].a; }
};
template <typename T>
const Info P<T>::Ops[] = {{1, 'a'}, {2, 'b'}, {3, 'c'}};
template <typename T>
const size_t P<T>::NumOps = sizeof(Ops) / sizeof(Ops[0]);
int main() {
  if (P<int>::NumOps != 3)
    return 1;
  return P<int>::first() - 2;
}
