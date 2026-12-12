// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] a __declspec after a class-specifier's closing
// brace is the declarators' (ignored with none); dllimport is ignored on
// this target, on a member's definition too.  [ext:gnu_attributes]
// nothrow on a member's definition is its exception specification, which
// must be the member's ([except.spec]).
void after_class_body() {
  struct D {} __declspec(deprecated); // expected-warning {{attribute 'deprecated' is ignored, place it after "struct" to apply attribute to type declaration}}
  struct __declspec(align(4)) S {} __declspec(align(8)) s1;
  S s2;
  _Static_assert(__alignof(S) == 4, "");
  _Static_assert(__alignof(s1) == 8, "");
  _Static_assert(__alignof(s2) == 4, "");
}
struct G {} __declspec(align(16)) g;
_Static_assert(__alignof(g) == 16, "");
_Static_assert(__alignof(G) == 1, "");

struct M {
  void a();
  __attribute__((nothrow)) void b();
  void c();
};
__attribute__((nothrow)) void M::a() {} // expected-error {{exception specification in declaration does not match previous declaration}} expected-note@-4 {{previous declaration is here}}
__attribute__((nothrow)) void M::b() {}
__declspec(dllimport) void M::c() {} // expected-warning {{__declspec attribute 'dllimport' is not supported}}
