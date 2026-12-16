/* a subscript of a pointer to function is a substitution failure
   (harfbuzz hb_get tries f[v]) */
template <class F> auto sub(F &&f, int v, int) -> decltype(f[v]) { return f[v]; }
template <class F> int sub(F &&f, int v, long) { return f(v); }
int twice(int x) { return 2 * x; }
int main() { return sub(twice, 3, 0) != 6; }
