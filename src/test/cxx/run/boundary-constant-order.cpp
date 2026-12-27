// The object file names a copied constant by the order in which the code
// that copies it is made, not by when the analysis met it: the header's
// scaled<int> is defined at the boundary or at the end of the translation
// unit, before or after this file's constant
#include "boundary-constant-order.h"
Triple own()
{
    constexpr Triple base = {4, 5, 6};
    Triple made = base;
    return made;
}
int main() { return twice().a != 2 || own().c != 6 || twice().c != 3; }
