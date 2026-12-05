// [expr.cond]/7.3, [conv.array]: c ? PathPtr : Path in a const member, a
// const pointer lvalue and an array of pointers: the array becomes a prvalue
// pointer, and the result is a prvalue of the composite pointer type
// const Elem * (clang's APValue.cpp getPath).
typedef const void *Elem;
struct D {
  Elem Path[2];
  Elem *PathPtr;
  int n;
  bool has() const { return n > 2; }
  const Elem *get() const { return has() ? PathPtr : Path; }
};
Elem other[1];
int main() {
  D d{{nullptr, nullptr}, other, 1};
  if (d.get() != d.Path)
    return 1;
  d.n = 3;
  return d.get() == other ? 0 : 2;
}
