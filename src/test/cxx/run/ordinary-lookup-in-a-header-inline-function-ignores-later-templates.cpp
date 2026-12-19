/* cxx-run-flags: -std=c++20 */
#include "ordinary-lookup-in-a-header-inline-function-ignores-later-templates.h"
int main()
{
    if (h("ab") == 1)
        return 0;
    return 1;
}
