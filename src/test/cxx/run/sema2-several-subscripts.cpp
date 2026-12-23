/* cxx-run-flags: -std=c++23 -fsema2 */
/* P2128R6: operator[] of any number of arguments, default ones and packs too; C++23 */
struct M { int v[4][4]; int &operator[](int i, int j) { return v[i][j]; } int operator[]() const { return 100; } int operator[](int i, int j, int k = 5) const { return i + j + k; } };
template <class T, class... I> int at(const T &t, I... i) { return t[i...]; }
template <class T> struct W { T t; int operator[](this const W &w, T a, T b) { return w.t + a * b; } int both() { return (*this)[2, 3]; } };
struct V { template <class... I> int operator[](I... i) const { return sizeof...(i); } };
int main() { M m{}; m[1, 2] = 7; const M &c = m; W<int> w{1}; V v; int a[3]{1, 2, 3};
  return m[1, 2] + c[] + c[1, 2] + at(m) + at(c, 3, 4) + w[4, 5] + w.both() + v[] + v[1] + v[1, 2, 3] + at(a, 2) - (7 + 100 + 8 + 100 + 12 + 21 + 7 + 0 + 1 + 3 + 3); }
