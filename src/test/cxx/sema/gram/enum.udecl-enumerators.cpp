// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [namespace.udecl]/3, /8 (C++20): a using-declaration may name an
// enumerator in a class and outside one; [enum.udecl]/1 the enumeration
// has a reachable enum-specifier; [basic.scope.declarative]/4 conflicts.
namespace One { enum E2 { e2 }; }
struct S { using One::e2; One::E2 c = e2; };
struct X { enum E { e }; enum class F { f }; }; // expected-note {{target of using declaration}}
using X::e;
using X::F::f; // expected-note {{using declaration}}
int use = e + (int)f;
void f(); // expected-error {{declaration conflicts with target of using declaration already in scope}}

namespace Bob { namespace Kevin { enum class K { Stuart, AlsoStuart }; using enum K; } } // expected-note 2 {{target of using declaration}}
namespace Foo {
int Stuart; // expected-note {{conflicting declaration}}
using Bob::Kevin::Stuart; // expected-error {{target of using declaration conflicts with declaration already in scope}}
}
namespace Foo2 {
using Bob::Kevin::AlsoStuart; // expected-note {{using declaration}}
int AlsoStuart; // expected-error {{declaration conflicts with target of using declaration already in scope}}
}

namespace Stuart2 { enum class C : int; } // expected-note {{declared here}}
using enum Stuart2::C; // expected-error {{is incomplete}}

enum E { x };
void block_scope() { int E; using enum E; }
using Alias = E;
using enum Alias;

struct Q { enum F { qf }; };
template <typename T> struct H : Q {
    using Q::F;
    Q::F F = qf;
};
H<int> h = {};
