/* [over.match.ref]/1.1, [over.match.copy]/1.2: an explicit conversion
   function template is no candidate of an implicit conversion sequence and
   is not deduced: its default template argument, which would instantiate
   Bits<Pair<double>> (a hard error), is not substituted (llvm-libc's
   DyadicFloat::operator T() beside NumberPair<double> in V8's ieee754.cc) */
template <class T> struct Bits {
  static_assert(sizeof(T) == 8, "Unsupported type");
  static constexpr int len = 52;
};
template <bool B, class T = void> struct ei {};
template <class T> struct ei<true, T> { using type = T; };
struct Dy {
  double v;
  template <class T, class = typename ei<(Bits<T>::len < 128)>::type>
  explicit constexpr operator T() const { return static_cast<T>(v); }
};
template <class T> struct Pair { T hi, lo; };
int take(const Pair<double> &p) { return static_cast<int>(p.hi); }
int take(Dy d) { return static_cast<int>(d.v) + 10; }
int main() {
  Dy d{2.0};
  if (take(d) != 12) return 1;
  if (static_cast<double>(d) != 2.0) return 2;
  return 0;
}
