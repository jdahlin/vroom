/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.access]/4: a member named by an unqualified name in a
   member function is access checked too, protected ones through the
   implicit object ([class.protected]/1) */
class Base { int priv; };
class Test : public Base {
  void test() { priv = 1; }
};
class T2 : public Base {
  void test() { int x = priv; }
};
