template <class Compare> struct base : Compare {
  using Compare::Compare;
  explicit base(Compare c) : Compare(c) {}
  explicit operator Compare() const { return *this; }
};
struct L { L() = default; L(int) {} };
base<L> b(1);
