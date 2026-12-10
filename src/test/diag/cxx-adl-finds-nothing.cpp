/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording; a friend of T is found for f(t), not for f(s) */
namespace test_friend1 {
  namespace N {
    struct S;
    struct T {
      friend void f(S); // #1
    };
    struct S { S(); S(T); };
  }

  void test() {
    N::S s;
    N::T t;
    f(s); // expected-error {{use of undeclared}}
    f(t); // ok, #1
  }
}

