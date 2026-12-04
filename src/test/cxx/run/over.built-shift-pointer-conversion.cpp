// [over.match.oper]/3.3, [over.built]/18: DB << p, DB a class with
// operator bool, p a class whose only conversion yields a pointer: no
// built-in operator<< takes p (integral operands only), so the operator
// function taking a pointer is chosen (clang's StreamingDiagnostic <<
// CanonicalDeclPtr<FunctionDecl> in Diagnostic.h).
struct Decl {
  int id;
};
struct Stream {
  int sum = 0;
  operator bool() const { return true; }
};
const Stream &operator<<(const Stream &s, const Decl *d) {
  const_cast<Stream &>(s).sum += d->id;
  return s;
}
template <class T> struct CanonicalPtr {
  T *p;
  operator T *() const { return p; }
};
template <class T> const Stream &put(const Stream &s, T &&v) {
  return s << static_cast<T &&>(v);
}
int main() {
  Decl d{7};
  Stream s;
  put(s, CanonicalPtr<Decl>{&d});
  return s.sum == 7 ? 0 : 1;
}
