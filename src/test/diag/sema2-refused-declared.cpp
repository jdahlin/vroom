/* diag-vxx-flags: -std=c++20 -fsema2 */
/* a refused declaration suppresses the errors of the names it declares,
   not of those it only uses */
#define REFUSED __attribute__((swift_error(2, 2)))
typedef int REFUSED v4, v5[sizeof(swift_error)];
enum { e1, e2 = sizeof(int REFUSED) };
struct REFUSED Tagged {
    int member;
};
v4 g(v4 parameter);
int declared() { return sizeof(v4) + sizeof(v5) + e1 + e2 + sizeof(Tagged); }
int attribute_name() { return swift_error; }
int parameter_name() { return parameter; }
int member_name() { return member; }
/* (a declarator with an asm label, as libc headers write them) */
extern "C++" int labelled(void) noexcept __asm__("other");
namespace in { using ::labelled; }
