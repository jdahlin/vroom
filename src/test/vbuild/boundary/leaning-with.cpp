// shared: it has what the file it includes leans on
#include "leaning-base.h"
#include "leaning-on.h"
int with(const Base *b)
{
    return held(b);
}
