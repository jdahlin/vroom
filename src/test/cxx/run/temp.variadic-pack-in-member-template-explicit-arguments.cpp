struct Sw {
  int r = 0;
  template <class C, class F> Sw &Case(F &&f) { r += f(C()); return *this; }
  template <class C, class C2, class... Cs, class F>
  Sw &Case(F &&f) {
    this->template Case<C>(f);
    return this->template Case<C2, Cs...>(f);
  }
};
template <class D> struct Sw2 {
  int r = 0;
  template <class C, class F> D &Case(F &&f) { r += f(C()); return static_cast<D &>(*this); }
  template <class C, class C2, class... Cs, class F> D &Case(F &&f) {
    D &d = static_cast<D &>(*this);
    return d.template Case<C>(f).template Case<C2, Cs...>(f);
  }
};
struct Der : Sw2<Der> {};
int main() {
  Sw s;
  auto f = [](auto v) { return int(sizeof(v)); };
  s.Case<int, char, long>(f);
  Der d;
  d.Case<int, char, short, long>(f);
  return (s.r == 4 + 1 + sizeof(long) && d.r == 4 + 1 + 2 + sizeof(long)) ? 0 : 1;
}
