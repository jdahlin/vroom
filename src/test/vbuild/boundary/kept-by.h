// ... which this header does
#pragma once
#include "kept-class.h"
inline int kept_by(Kept<short> &of)
{
    return of.value;
}
