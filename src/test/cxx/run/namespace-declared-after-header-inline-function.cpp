// [basic.scope.pdecl]: a namespace declared after a header's inline function
// does not hide the enclosing namespace's from that function's body, which is
// analysed when the unit ends
#include "namespace-declared-after-header-inline-function.h"

namespace outer {
namespace compiler {
namespace internal {
int unrelated();
} // namespace internal
} // namespace compiler
} // namespace outer

int main()
{
    long value = 7;
    if (!outer::compiler::cpp::Has(&value, 7))
        return 1;
    if (outer::compiler::cpp::Has(&value, 8))
        return 2;
    return 0;
}
