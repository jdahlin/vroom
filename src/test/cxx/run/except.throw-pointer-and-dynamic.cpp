/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
/* cxx-run-flags: -fexceptions */
// [except.throw], [except.handle]: a pointer is thrown by value and caught as itself or as
// void *; a class with virtual functions and a copy constructor of its own is copied by it
// when a handler takes it by value, and a base reference sees the derived object.
extern "C" int printf(const char *, ...);
static int copies;
struct Base {
  int tag;
  Base(int t) : tag(t) {}
  Base(const Base &o) : tag(o.tag + 100) { copies++; }
  virtual ~Base() {}
  virtual int id() const { return 1; }
};
struct Derived : Base {
  int extra;
  Derived(int t) : Base(t), extra(7) {}
  int id() const override { return 2; }
};
int target = 5;
int main() {
  int seen = 0;
  try {
    throw &target;
  } catch (int *p) {
    seen += *p;
  }
  try {
    throw &target;
  } catch (void *p) {
    seen += *static_cast<int *>(p) * 10;
  }
  try {
    throw static_cast<const char *>("x");
  } catch (const char *s) {
    seen += s[0] == 'x' ? 100 : 0;
  }
  if (seen != 155)
    return 1;
  try {
    throw Derived(3);
  } catch (const Base &b) {
    if (b.id() != 2 || b.tag < 3)
      return 2;
  }
  try {
    throw Derived(4);
  } catch (Derived d) {
    if (d.id() != 2 || d.extra != 7 || d.tag < 100)
      return 3;
  }
  if (copies < 1)
    return 4;
  return 0;
}
