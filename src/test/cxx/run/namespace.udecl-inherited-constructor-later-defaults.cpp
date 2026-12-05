// [namespace.udecl]/16, [class.mem]/7: a constructor inherited from a
// member class of the enclosing class gets its default arguments, which
// are analysed only at the enclosing class's end (clang's Parser.h
// RevertingTentativeParsingAction).
struct P {
  class T { P &p; public: explicit T(P &q, bool u = false) : p(q) {} void Revert() {} };
  class R : private P::T { public: using T::T; ~R() { Revert(); } };
  bool f() { auto g = [this]() { R pa(*this); return true; }; R pb(*this); return g(); }
};
int main() { P p; return p.f() ? 0 : 1; }
