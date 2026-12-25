/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.def]/5, [class.mem]/15, [dcl.type.elab]/3:
   what a class type may not do */
struct A;
A a;            /* [basic.def]/5: incomplete */
struct B {
    B b;        /* [class.mem]/15: incomplete until its } */
};
union A u;      /* [dcl.type.elab]/3 */
