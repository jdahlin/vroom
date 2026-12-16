/* [temp.explicit]/10: an explicit instantiation declaration of a class names
   its static data members: no definition of N<char>::id here, the unit with
   the explicit instantiation has it (libstdc++'s extern template
   numpunct<char>, whose id the library defines).  The units' definitions
   differ in value, so a copy made here would win the link. */
/* cxx-run-units: extern-template-static-member.cpp */
#include "units/extern-template-static-member.h"

extern template struct N<char>;

int main()
{
    return N<char>::id == 5 ? 0 : 1;
}
