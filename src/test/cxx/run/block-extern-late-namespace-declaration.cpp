/* [basic.link]/7: a block-scope function declaration declares a function of
   the namespace, which a later declaration there redeclares: the inline
   function from the header, whose body is analysed at the end of the
   translation unit, calls it (std::thread's destructor). */
#include "block-extern-late-namespace-declaration.h"
namespace lib {
int answer(int x);
}
int lib::answer(int x)
{
    return x + 3;
}
int main()
{
    return lib::ask() == 7 ? 0 : 1;
}
