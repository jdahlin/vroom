// [basic.scope.pdecl]: a type that a using-directive's namespace declares
// after a member declarator is not found by it; the member named lib::R.
#include "units/udir-type-after-member.h"
int main()
{
    lib::Ranges g;
    lib::R r{3};
    return g.size(r) == 3 ? 0 : 1;
}
