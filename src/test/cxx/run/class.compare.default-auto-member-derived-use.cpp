/* cxx-run-flags: -std=c++20 */
/* [dcl.spec.auto], [class.compare.default]: a member `constexpr auto operator<=>(const Base &) const = default` of a class template, used by < on a derived class (V8 TimeBase, TimeTicks), deduces its return type. */
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator!=(strong_ordering a, int) { return a.v != 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0},
    strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
class Ticks;
class Delta {
 public:
  constexpr Delta() = default;
  constexpr auto operator<=>(const Delta &) const = default;
 private:
  template <class T> friend class Base;
  explicit constexpr Delta(long d) : delta_(d) {}
  long delta_ = 0;
};
class Consts {
 public:
  static constexpr long kScale = 1000;
  constexpr auto operator<=>(const Consts &) const = default;
};
template <class D> class Base : public Consts {
 public:
  Base() = default;
  explicit constexpr Base(long v) : v_(v) {}
  D &operator=(D other) { v_ = other.v_; return *static_cast<D *>(this); }
  D operator+(Delta delta) const { return D(delta.delta_ + v_); }
  D operator-(Delta delta) const { return D(v_ - delta.delta_); }
  constexpr auto operator<=>(const Base &) const = default;
  long v_ = 0;
};
class Ticks : public Base<Ticks> {
 public:
  Ticks() = default;
  explicit constexpr Ticks(long v) : Base<Ticks>(v) {}
  static Ticks Now() { Ticks t; t.v_ = 5; return t; }
};
class Stamp : public Base<Stamp> {
 public:
  Stamp() = default;
  explicit constexpr Stamp(long v) : Base<Stamp>(v) {}
  static Stamp Now() { Stamp t; t.v_ = 7; return t; }
};
struct C {
  Ticks end_;
  Stamp at_;
  bool Check() { return at_ < Stamp::Now(); }
};
int main() { C c; return c.Check() ? 0 : 1; }
