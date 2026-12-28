// missed: it makes the class itself, that the other header had made before
#include "kept-class.h"
int kept_own()
{
    Kept<short> own = {1};
    return own.value;
}
