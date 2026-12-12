// [temp.dep.constexpr]/2: a non-type template parameter whose type has an
// array bound that depends on another parameter: the argument is converted
// to the type with the bound substituted.
int arr4[4], arr8[8];
template <typename T, int (*P)[sizeof(T)]> int h() { return sizeof(*P) + (*P)[1]; }
template <int N, int (*P)[N]> struct S {
  static int get() { return sizeof(*P) / sizeof(int) + N; }
};
int main() {
  arr4[1] = 3;
  arr8[1] = 5;
  if (h<int, &arr4>() != 19) return 1;
  if (h<double, &arr8>() != 37) return 2;
  if (S<8, &arr8>::get() != 16) return 3;
  if (S<4, &arr4>::get() != 8) return 4;
  return 0;
}
