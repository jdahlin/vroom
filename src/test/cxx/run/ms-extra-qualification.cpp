/* cxx-run-flags: -fms-extensions -w */
// [ext:microsoft_declspec] in Microsoft mode a member declaration
// qualified by its own class is accepted, the qualification extra: the
// constructor, member functions and static data member are the class's.
struct D {
  int v;
  D::D() : v(3) {}
  int D::get() { return v; }
  static int D::s;
  void D::h();
};
void D::h() { v += 10; }
int D::s = 4;
int main() {
  D d;
  d.h();
  return d.get() + D::s == 17 ? 0 : 1;
}
