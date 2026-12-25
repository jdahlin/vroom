/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.link], [basic.def.odr]: the used entities only this translation unit
   can define (clang says so of a unit without other errors) */
typedef struct {
} const NoLinkage1;
auto x = [] {};
typedef decltype(x) NoLinkage2;
extern NoLinkage1 no_linkage1();
extern NoLinkage2 no_linkage2();
inline auto y = [] {};
extern decltype(y) visible();
namespace
{
struct Internal {
};
} // namespace
Internal internal();
Internal unused();
extern inline int not_defined;
extern inline int defined_later;
void uses()
{
    no_linkage1();
    no_linkage2();
    visible();
    internal();
    not_defined = defined_later;
}
inline int defined_later = 1;
