// [ext:gnu_attributes] weak on COFF: a weak external, whose default a
// definition in another object replaces; vague linkage is a COMDAT, of which
// the linker keeps one.  extern "C": one name in every mangling.
extern "C" {
__attribute__((weak)) int weak_function(int a) { return a + 1; }
__attribute__((weak)) int weak_variable = 3;
__attribute__((weak)) int weak_zero;
inline int inline_function(int a) { return a + 2; }
__declspec(selectany) int any_variable = 7;
int uses()
{
    return weak_function(1) + weak_variable + weak_zero + inline_function(1) +
           any_variable;
}
}
