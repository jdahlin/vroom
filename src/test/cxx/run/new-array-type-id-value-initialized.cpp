// [expr.new]/6, [dcl.init]/11: new A() of an array type-id A value-
// initializes each element; in a template, new C() with C an array type.
static int made, unmade;
struct N {
  int v;
  N() : v(7) { ++made; }
  ~N() { ++unmade; }
};
template <class C> void *object_creator() { return new C(); }
typedef int Ints[5];
int main() {
  N *p = static_cast<N *>(object_creator<N[4]>());
  if (made != 4 || p[3].v != 7)
    return 1;
  delete[] p;
  if (unmade != 4)
    return 2;
  int *q = new Ints();
  for (int i = 0; i < 5; i++)
    if (q[i])
      return 3;
  delete[] q;
  typedef N Three[3];
  N *r = new Three();
  if (made != 7)
    return 4;
  delete[] r;
  return unmade == 7 ? 0 : 5;
}
