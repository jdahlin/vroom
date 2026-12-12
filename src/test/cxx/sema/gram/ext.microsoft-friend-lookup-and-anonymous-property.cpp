// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] -fms-extensions alone keeps the standard
// lookup of a friend's name ([namespace.memdef]/3: the innermost
// enclosing namespace; only clang's MS compatibility looks further), and
// a property shall be named.
class Bar {
public:
  static int g();
};
namespace NS {
class Baz {
  int p; // expected-note {{implicitly declared private here}}
  friend class Bar;
};
}
int Bar::g() {
  NS::Baz b;
  return b.p; // expected-error {{'p' is a private member of 'NS::Baz'}}
}
struct StructWithUnnamedMember {
  int GetV();
  __declspec(property(get = GetV)) int : 10; // expected-error {{anonymous property is not supported}}
};
