/* [temp.over]/1, [dcl.meaning]: a qualified friend naming a function of a
   name the namespace's function templates share (llvm::operator<<) */
namespace llvm {
struct OS { int n = 0; };
class P;
template <class T> OS &operator<<(OS &o, const T &) { return o; }
OS &operator<<(OS &o, const P *p);
class P {
  int k = 4;
  __attribute__((visibility("default"))) friend OS &llvm::operator<<(OS &o, const P *p);
};
OS &operator<<(OS &o, const P *p) { o.n = p->k; return o; }
}
int main() { llvm::OS o; llvm::P p; o << &p; return o.n == 4 ? 0 : 1; }
