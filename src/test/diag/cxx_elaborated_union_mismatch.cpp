/* [dcl.type.elab]/3: the union class-key refers to a union, and only to one */
/* diag-differs: clang words it "use of 'A' with tag type that does not match previous declaration" */
class A {};
void a3(union A);
template <class T> struct B { class Member {}; };
void b3(union B<float>);
void c3(union B<float>::Member);
union U;
struct U {};
