/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.type.cv], [basic.type.qualifier]: what a cv-qualified type may
   not do */
const int a;                  /* [dcl.init]/7 */
typedef const int ConstInt;
ConstInt b;                   /* the same, through a typedef-name */
extern const int c;
int c;                        /* [basic.link]/11: another type */
const int d = 1;
const int d = 2;              /* [basic.def.odr]/1 */
const int e();
int e();                      /* [over.load]/2.1 */
int f()
{
    const int local;          /* [dcl.init]/7 */
    return 0;
}
const int main()              /* [basic.start.main]/3 */
{
    return 0;
}
