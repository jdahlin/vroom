/* [dcl.typedef]/2: an alias-declaration that is not a template's may
   define a class (LLVM's MCSymbol: using NameEntryStorageTy = union {...}) */
struct S {
  using Storage = union { const int *p; unsigned long long pad; };
  Storage st;
  int get() const { return *st.p; }
};
using G = struct { int a, b; };
template <class T> struct TS { using U = union { T t; char c; }; U u; };
int main() { int x = 5; S s; s.st.p = &x; G g{1, 2}; TS<int> t; t.u.t = 3;
  return s.get() + g.b + t.u.t == 10 ? 0 : 1; }
