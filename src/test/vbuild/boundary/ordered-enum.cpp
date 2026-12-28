// shared: Mode is declared by the file included too, not only by the one
// that declares it first in vbuild's
#include "ordered-a.h"
int doubled(Mode m)
{
    return 2 * mode_of(m);
}
