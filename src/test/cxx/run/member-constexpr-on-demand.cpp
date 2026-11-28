/* [temp.inst]/11: a static constexpr member function of a class template's
   specialization called in a member declaration of the class being
   instantiated is defined on demand (Highway's
   using LargerD = CappedTag<LargerT, MaxUnitLanes()>) */
template <unsigned long N> struct tag { static constexpr unsigned long n = N; };
template <class T> struct unit {
  static constexpr unsigned long lanes() { return 16 / sizeof(T); }
  using D = tag<lanes()>;
};
int main() { return unit<int>::D::n == 4 ? 0 : 1; }
