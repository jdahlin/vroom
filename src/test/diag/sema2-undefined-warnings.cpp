/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.def.odr]/10: a used function or variable this translation unit
   alone can define, and does not */
static int internal();
static int unused();
static int defined();
inline int inline_();
namespace
{
extern int variable;
int function();
} // namespace
int uses()
{
    return internal() + defined() + inline_() + variable + function() +
           sizeof(unused());
}
static int defined()
{
    return 1;
}
