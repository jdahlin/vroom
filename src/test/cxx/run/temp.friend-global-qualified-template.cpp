// [temp.friend]/3: template <class, class...> friend struct ::M; names the
// global namespace's class template (clang's ParentMapContext.cpp).
template <typename, typename...> struct M;
class P {
  template <typename, typename...> friend struct ::M;
  int secret = 7;
};
template <typename T, typename... U> struct M {
  static int get(const P &p) { return p.secret - 7; }
};
int main() { return M<int, char>::get(P()); }
