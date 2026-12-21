/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.bit]: bit-fields ill-formed; clang's messages */
struct S {
    int neg : -1;              /* negative width */
    int zero : 0;              /* a named one of no width */
    double d : 3;              /* not integral */
    static int st : 2;         /* static */
    int ok : 3;
};
int *address(S &s) { return &s.ok; }       /* /3: no address */
int &bind(S &s) { return s.ok; }           /* /3: no non-const reference */
unsigned long size(S &s) { return sizeof(s.ok); }   /* [expr.sizeof]/1 */
