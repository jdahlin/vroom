/* vcc-flags: -std=c2y */
/* _Countof (C2y 6.5.4.5): a constant unless the outermost bound is variable, and then evaluated once */
struct s { int a[4]; };
int a[5], b[3][7];
_Static_assert(_Countof(a) == 5 && _Countof b == 3 && _Countof(*b) == 7);
_Static_assert(_Countof(int[9][2]) == 9 && _Countof "abc" == 4);
_Static_assert(_Countof((int[]){1, 2, 3}) == 3);
_Static_assert(_Countof(((struct s *)0)->a) == 4);
_Static_assert(_Generic(_Countof(a), __SIZE_TYPE__: 1, default: 0));
_Static_assert(_Countof(int[0]) == 0);
__attribute__((noinline)) static int check(int n) {
  int started = n;
  int v[n][3], w[4][n], (*p)[n] = w;
  int i = 0;
  n += 100;
  if (_Countof(v) != started || _Countof v != started) return 1;
  /* the outermost bound is constant: nothing is evaluated */
  if (__builtin_constant_p(_Countof(w)) != 1 || _Countof(w) != 4) return 2;
  if (_Countof(v[i++]) != 3 || i != 0) return 3;
  if (_Countof(int[6][i++]) != 6 || i != 0) return 4;
  /* variable: evaluated */
  if (_Countof(int[++i + 1][2]) != 2 || i != 1) return 5;
  if (_Countof(*p++) != started || p != w + 1) return 6;
  n = 5;
  typedef int T[n];
  n = 9;
  T t;
  if (_Countof(T) != 5 || _Countof(t) != 5) return 7;
  return 0;
}
int main(void) {
  if (check(3) || check(11)) __builtin_abort();
  return 0;
}
