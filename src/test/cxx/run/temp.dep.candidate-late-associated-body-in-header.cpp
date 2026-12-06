/* [temp.dep.candidate]/1: see units/dep-candidate-late-associated-body.h:
   the call finds llvm's template (argument-dependent lookup) and
   sampleprof's function declared before the class; the one declared after
   it is no candidate. */
#include "units/dep-candidate-late-associated-body.h"
int main()
{
    llvm::sampleprof::C c;
    if (c.g() != 10)
        return 1;
    return 0;
}
