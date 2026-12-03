// [temp.deduct]/8 (C++17): deducing T as an abstract class makes the
// template's parameter of abstract type; the candidate drops out and
// emit(B &) is called (LLVM's OptimizationRemarkEmitter::emit).
struct B { virtual void f() = 0; };
struct D : B { void f() override {} };
struct E {
  int n = 0;
  void emit(B &) { n += 1; }
  template <class T> void emit(T b, decltype(b()) * = nullptr) { n += 10; }
};
int main() { E e; D d; B &b = d; e.emit(b); e.emit(d); return e.n == 2 ? 0 : 1; }
