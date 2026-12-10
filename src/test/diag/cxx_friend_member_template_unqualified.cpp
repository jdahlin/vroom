/* [temp.friend]/4: only a dependent member's friend template turns access
   control off; two template heads for an unqualified name do not */
/* diag-differs: clang words it "extraneous template parameter list" */
struct S {
  template<class T> template<class U> friend void f();
private:
  int n;
};
int g(S &s) { return s.n; }
