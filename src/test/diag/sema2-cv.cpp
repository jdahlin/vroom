/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.type.cv], [basic.type.qualifier]: const and volatile in a
   decl-specifier-seq qualify the type the other specifiers name.  No
   diagnostic. */
const int a = 1;
volatile int b;
int const c = 2;              /* the order of specifiers is free */
const volatile int d = 3;
typedef const int ConstInt;
ConstInt e = 4;
const ConstInt f = 5;         /* [dcl.type.cv]/1: redundant, ignored */
extern const int g;           /* [dcl.init]/7: no definition */
const int g = 6;              /* stays external: [basic.link]/3.2 */
const int h = a;              /* [conv.lval]/1: the prvalue is int */
int i = a;
const int returns_const();
int j = returns_const();      /* [expr.type]/2: the call is int */
int take(int value);
int k = take(a);              /* [over.ics.scs]: an exact match */
int main()
{
    const int local = 7;
    return take(local);
}
