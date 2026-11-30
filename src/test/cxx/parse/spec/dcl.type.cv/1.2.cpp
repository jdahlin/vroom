// [dcl.type.cv] Example 1, part 2 (paragraph 4), work/spec/cxx-spec/dcl/dcl.type.cv.md
// needs: P5
// status: annotated
void example() {
struct X {
  mutable int i;
  int j;
};
struct Y {
  X x;
  Y();
};

const Y y;
y.x.i++;                                // well-formed: mutable member can be modified
y.x.j++;                                // error: const-qualified member modified // semantic
Y* p = const_cast<Y*>(&y);              // cast away const-ness of y
p->x.i = 99;                            // well-formed: mutable member can be modified
p->x.j = 99;                            // undefined behavior: modifies a const subobject
}
