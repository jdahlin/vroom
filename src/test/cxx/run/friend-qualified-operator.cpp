/* [class.friend], [dcl.meaning]: a namespace-qualified friend naming an
   operator function, after a GNU attribute (LLVM's PseudoSourceValue:
   friend raw_ostream &llvm::operator<<) */
namespace llvm {
struct OS { int n = 0; };
class P;
OS &operator<<(OS &o, const P *p);
class P {
  int k = 4;
  __attribute__((visibility("default"))) friend OS &llvm::operator<<(OS &o, const P *p);
};
OS &operator<<(OS &o, const P *p) { o.n = p->k; return o; }
}
int main() { llvm::OS o; llvm::P p; o << &p; return o.n == 4 ? 0 : 1; }
