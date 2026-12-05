// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [dcl.enum]: enum-specifiers analysis now gives a verdict on instead of
// refusing: class-typed enumerator values, enum-bases, packed enumerations,
// values that overflow, opaque declarations in a block and as explicit
// specializations, and names an elaborated enum specifier finds.
struct S { constexpr operator int() const { return 5; } };
enum Fixed : unsigned char { f5 = S(), f6, f10 = S() * 2 };
enum Unfixed { u5 = S() };
static_assert(f6 == 6 && f10 == 10 && u5 == 5, "");

enum G { g = G() }; // expected-error {{invalid use of incomplete type 'G'}} expected-note {{definition of 'G' is not complete until the closing '}'}}
enum H { h = (int)(H)0 }; // expected-error {{'H' is an incomplete type}} expected-note {{definition of 'H' is not complete until the closing '}'}}
enum Self { s1 = Self::s2, s2 }; // expected-error {{no member named 's2' in 'Self'}}

int nonconst = 8;
enum NC : unsigned char { nce = nonconst }; // expected-error {{enumerator value is not a constant expression}} expected-note {{read of non-const variable}} expected-note@-1 {{declared here}}

enum class Scoped { s32 = 32 };
enum class Other : unsigned short { o = Scoped::s32 }; // expected-error {{value of type 'Scoped' is not implicitly convertible to 'unsigned short'}}

enum Redeclared : int; // expected-note {{previous declaration is here}}
enum Redeclared : short; // expected-error {{enumeration redeclared with different underlying type 'short' (was 'int')}}

struct C {}; // expected-note {{previous use is here}}
enum C { c1 }; // expected-error {{use of 'C' with tag type that does not match previous declaration}}
namespace N {} // expected-note {{previous definition is here}}
enum N { n1 }; // expected-error {{redefinition of 'N' as different kind of symbol}}

enum BitIntBase : _BitInt(33) { bi }; // expected-error {{'_BitInt(33)' is an invalid underlying type}}
enum FloatBase : float { fb }; // expected-error {{non-integral type 'float' is an invalid underlying type}}

// [ext:gnu_attributes] packed: the smallest underlying type from char up
enum __attribute__((packed)) P1 { a1, b1 = 200 };
enum __attribute__((packed)) P2 { a2 = -1, b2 = 100 };
enum __attribute__((packed)) P3 { a3 = 300 };
enum __attribute__((packed)) P4 : int { a4 };
static_assert(sizeof(P1) == 1 && sizeof(P2) == 1 && sizeof(P3) == 2 && sizeof(P4) == 4, "");
static_assert(__is_same(__underlying_type(P1), unsigned char), "");
static_assert(__is_same(__underlying_type(P2), signed char), "");
static_assert(__is_same(decltype(+a1), int), "");

// an increment no integer type holds wraps (clang's -Wenum-too-large)
enum Wraps { w1 = 0xFFFFFFFFFFFFFFFEull, w2, w3 }; // expected-warning {{not representable in the largest integer type}}
static_assert(w3 == 0, "");

// [dcl.enum]/7: no integral type holds them: clang's -Wenum-too-large, the
// values wrapped in long long
enum TooWide { // expected-warning {{enumeration values exceed range of largest integer}}
    tw1 = -__LONG_MAX__ - 1,
    tw2 = 2 * (unsigned long)__LONG_MAX__
};
static_assert(__is_same(__underlying_type(TooWide), long long), "");
static_assert(tw2 == -2, "");

// [dcl.enum]/3: an opaque-enum-declaration is a block-declaration
int block() {
    enum E : int;
    enum E : int { e };
    return e;
}

// [temp.expl.spec]/1.7: a member enumeration declared, then defined
template <typename T> struct D { enum class E; enum F : int; enum class G : short; }; // expected-note {{previous declaration is here}}
template <> enum class D<int>::E;
template <> enum class D<int>::E { e2 };
D<int>::E d2 = D<int>::E::e2;
template <> enum D<char>::F : int;
template <> enum D<char>::F : int { df };
int use_df = D<char>::df;
template <> enum class D<long>::G : int; // expected-error {{enumeration redeclared with different underlying type 'int' (was 'short')}}

// [dcl.type.elab]/3: the enum keyword agrees with what the name refers to
struct A; // expected-note {{previous use is here}}
void elaborated(enum A); // expected-error {{use of 'A' with tag type that does not match previous declaration}}
typedef int I; // expected-note {{declared here}}
void elaborated_typedef(enum I); // expected-error {{typedef 'I' cannot be referenced with the 'enum' specifier}}
