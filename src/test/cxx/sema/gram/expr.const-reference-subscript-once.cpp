// [dcl.init.ref]/5: binding a reference to a subscript evaluates it once.
constexpr int f() {
  int a[2] = {10, 20};
  int i = 0;
  int &r = a[i++];
  return i * 100 + r;
}
static_assert(f() == 110);
