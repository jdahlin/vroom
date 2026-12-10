/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording and [expr.prim.id] */
struct S {
  union {
    char c;
  };
  int n;
};
int size = sizeof(S::n);
void f() {
  S::c;
}
