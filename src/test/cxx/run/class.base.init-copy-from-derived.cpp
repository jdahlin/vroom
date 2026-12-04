// [class.base.init]/7: a base without constructors copied from an object
// of a class derived from it, through the implicit copy constructor
// (clang's CodeGenFunction(cgm) : CodeGenTypeCache(cgm), cgm a
// CodeGenModule that derives from CodeGenTypeCache).
struct Cache {
  int a;
  long b;
};
struct Module : Cache {
  int extra;
};
struct Function : Cache {
  Module &m;
  Function(Module &m) : Cache(m), m(m) {}
};
int main() {
  Module m{{3, 4}, 5};
  Function f(m);
  return f.a + f.b == 7 && &f.m == &m ? 0 : 1;
}
