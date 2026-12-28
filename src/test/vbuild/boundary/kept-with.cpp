// missed: it includes what makes the class, whose member it emits; that is not told from a class
// only another header makes
#include "kept-by.h"
int kept_with(Kept<short> &of)
{
    return kept_by(of);
}
