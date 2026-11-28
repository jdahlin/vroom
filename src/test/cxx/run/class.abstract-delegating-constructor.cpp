// [class.base.init]/6, [class.abstract]/2: an abstract class's constructor
// delegating to another of its constructors creates no object of the class.
struct Node {
  int k, p;
  Node(int k_, int p_ = 1) : k(k_), p(p_) {}
  Node(int k_, char c) : Node(k_, c + 1) {}
  virtual int get() const = 0;
};
struct D : Node {
  D() : Node(3, 'a') {}
  int get() const override { return k + p; }
};
int main() {
  D d;
  const Node &n = d;
  return n.get() - (3 + 'a' + 1);
}
