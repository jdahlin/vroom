class Base {
 protected:
  class Seg;
  static const int k = 3;
};
class Base::Seg { public: static int At(int x) { return x + Base::k; } };
class Test : public Base {
 public:
  using Base::Seg;
  using Base::k;
};
int main() { return Test::Seg::At(1) - 4 + Test::k - 3; }
