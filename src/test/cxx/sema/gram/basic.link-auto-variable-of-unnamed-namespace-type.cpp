// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [basic.link]: a namespace-scope variable deduced (auto) to a class of an
// unnamed namespace cannot be named in another translation unit, as when
// the type is written; [ext:gnu_attributes] a weak declaration cannot have
// internal linkage (a static, const or unnamed namespace's entity, or one
// of such a type); an object of an unnamed class is not internal.
namespace {
struct X {};
int in_unnamed __attribute__((weak)); // expected-error {{weak declaration cannot have internal linkage}}
}
namespace pr14776 {
X a = X();
auto b = X();
}
__attribute__((weak)) X t1; // expected-error {{weak declaration cannot have internal linkage}}
__attribute__((weak)) auto t2 = X(); // expected-error {{weak declaration cannot have internal linkage}}
static int s1 __attribute__((weak)); // expected-error {{weak declaration cannot have internal linkage}}
__attribute__((weak)) const int c1 = 1; // expected-error {{weak declaration cannot have internal linkage}}
static void f1() __attribute__((weak)); // expected-error {{weak declaration cannot have internal linkage}}
__attribute__((weak)) extern const int c2;
int use() { return sizeof(pr14776::a) + sizeof(pr14776::b); }
