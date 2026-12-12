// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [dcl.fct.default]/9, [class.local]/1: a local class in a default
// argument's lambda declares names of its own (Method, beside the
// enclosing class's Method); a use of the enclosing class's non-static
// member from it is still an error.
struct Enclosing {
  int m;
  void Method(char c = []() -> char {
    struct LocalClass {
      int Method() { return 0; }
    };
    return 0;
  }());
};
struct Other {
  int m;
  void Bad(int x = []() -> int {
    struct L {
      int g() { return m; } // expected-error {{use of non-static data member 'm' of 'Other' from nested type 'L'}}
    };
    return 0;
  }());
};
