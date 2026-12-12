// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.ics.rank]/3.2.1: binding a reference to an array is the identity,
// a subsequence of the array-to-pointer and qualification conversions to a
// pointer, though the two convert to different types.
int &g(const int (&)[2]);
float &g(const int *);
int &h(int (&)[2]);
float &h(const int *);
template <typename T, unsigned long N> int &f(const T (&)[N]);
template <typename T> float &f(const T *);
void test() {
  int arr[2] = {0, 0};
  int *arrp = arr;
  int &a = g(arr);
  int &b = h(arr);
  int &ir = f(arr);
  float &fr = f(arrp);
}
