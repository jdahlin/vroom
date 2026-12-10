/* diag-vpp-flags: -std=c++98 */
/* C++03 has no deleted functions: a virtual implicit destructor whose
   definition is ill-formed (a member's destructor is private) is an error
   at the class (clang reports it where the virtual table is needed); the
   class stays usable, and its later uses are not reported again */
/* diag-differs: clang reports at the member, with a note at the use */
class NoDestroy { ~NoDestroy(); };
struct A { virtual ~A(); };
struct B : virtual A { NoDestroy x; };
struct D : virtual B { virtual void foo(); ~D(); };
void D::foo() {}
struct Baz { B b; Baz() {} };
