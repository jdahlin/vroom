// [dcl.link]/4: a friend function first declared in a class inside a
// linkage-specification has C language linkage; its definition there
// is that function (an unmangled symbol).
extern "C" {
class Foo {
  int x;

public:
  Foo() : x(41) {}
  friend int bar(Foo *y);
};
int bar(Foo *y) { return y->x + 1; }
}
extern "C" int bar(Foo *);
int main() {
  Foo f;
  return bar(&f) == 42 ? 0 : 1;
}
