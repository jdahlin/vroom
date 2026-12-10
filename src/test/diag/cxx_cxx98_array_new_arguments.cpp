/* [expr.new]: before C++20's parenthesized aggregate initialization an
   array new's new-initializer is () or a braced-init-list */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "array 'new' cannot have initialization arguments" */
void f() {
  (void)new int[10](1, 2);
  typedef int T[10];
  (void)new T(1, 2);
  (void)new int[10]();
}
