class HB {
 protected:
  int Sim(int *h, bool f = true) { return f; }
};
template <typename M> class WH : public M, HB {
 public:
  using HB::Sim;
  int Sim(bool f = true) { return HB::Sim(nullptr, f); }
};
struct T0 {};
struct Test : WH<T0> {
  int run() { int x; return Sim(&x); }
};
int main() { Test t; return t.run() - 1; }
