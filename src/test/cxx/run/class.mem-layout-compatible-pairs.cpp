// [class.mem]/24: "Two standard-layout unions are layout-compatible if they
// have the same number of non-static data members and corresponding
// non-static data members (in any order) have layout-compatible types": a
// pair of classes found different is met again with the next member of the
// union, and is no more compatible then.
struct P { int i; };
struct Q { float f; };
union A { P a, b; };
union B { Q c, d; };
static_assert(!__is_layout_compatible(P, Q));
static_assert(!__is_layout_compatible(A, B));
struct SA { A a; };
struct SB { B b; };
static_assert(!__is_layout_compatible(SA, SB));
union C { P a; Q b; };
union D { Q b; P a; };
static_assert(__is_layout_compatible(C, D));
struct Both { C c; P p; Q q; };
struct Same { D c; P p; Q q; };
struct Other { D c; Q p; P q; };
static_assert(__is_layout_compatible(Both, Same));
static_assert(!__is_layout_compatible(Both, Other));

int main() { return 0; }
