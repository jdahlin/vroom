// [temp.expl.spec]/7, [temp.inst]/4: a virtual member whose template body
// is ill-formed for VEM<FL, double> (no APF == double) but which that
// specialization explicitly specializes: the specialization's body is
// the function (clang's ASTMatchersInternal.h ValueEqualsMatcher).
struct APF { explicit APF(double) {} double d = 1; double toD() const { return d; } };
struct FL { APF getValue() const { return APF(1.0); } };
template <class T> struct SI { virtual bool matchesNode(const T &) const = 0; virtual ~SI() {} };
template <typename T, typename ValueT>
class VEM : public SI<T> {
public:
  explicit VEM(const ValueT &e) : E(e) {}
  bool matchesNode(const T &Node) const override { return Node.getValue() == E; }
private:
  ValueT E;
};
template <>
inline bool VEM<FL, double>::matchesNode(const FL &Node) const {
  return Node.getValue().toD() == E;
}
int main() {
  VEM<FL, double> m(1.0);
  const SI<FL> &s = m;
  return s.matchesNode(FL()) ? 0 : 1;
}
