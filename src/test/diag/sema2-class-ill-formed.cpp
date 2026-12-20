/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.pre], [class.mem], [dcl.type.elab]: what a class may not do */
struct A {
    int x;
    int x;          /* [class.mem]/5 */
};
struct C {
};
struct C {          /* [basic.def.odr] */
};
union D;
struct D {          /* [dcl.type.elab]/3 */
};
namespace E {
}
struct E;           /* [basic.scope.declarative] */
