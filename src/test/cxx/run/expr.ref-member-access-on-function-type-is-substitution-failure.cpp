// [expr.ref]/2: the object expression of a class member access has class
// type; a function lvalue does not, and in the immediate context of a
// substitution that is a deduction failure ([temp.deduct]/8), not an error
// (llvm::ArrayRef's constructor from a container, tried with a function).
template <class T> T &&declval();
template <class T> struct Ref {
  int kind;
  Ref(const T *) : kind(1) {}
  template <class C, class = decltype(declval<const C &>().data() * 1 - 0)>
  Ref(const C &) : kind(2) {}
  template <class C, class = decltype(declval<const C &>().data(), 0)>
  Ref(C *) : kind(3) {}
};
struct Container {
  const int *data() const { return nullptr; }
};
void function() {}
int pick(Ref<int> r) { return r.kind; }
int pick_other(const void *) { return 9; }
template <class C, class = decltype(declval<const C &>().data())>
int has_data(const C &) { return 1; }
int has_data(...) { return 0; }
int main()
{
  if (has_data(function) != 0)
    return 1;
  if (has_data(Container()) != 1)
    return 2;
  int x = 0;
  if (pick(&x) != 1)
    return 3;
  return 0;
}
