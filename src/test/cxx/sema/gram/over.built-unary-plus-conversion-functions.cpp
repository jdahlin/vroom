// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built]/9, [over.match.best]/2: unary + has a candidate for every
// pointer type; when two of them select different conversion functions
// ([over.ics.rank]/3.3) none is best.  One function selected for each
// (operator T *() over operator const T *() const) is no ambiguity.
struct Y { operator const unsigned *() const; operator unsigned *(); };
void f() { Y y; (void)+y; }
struct Z { operator int *(); operator void *(); };
void g() { Z z; (void)+z; } // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}
struct B {};
struct D : B {};
struct W { operator D *(); operator B *(); };
void h() { W w; (void)+w; } // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}
