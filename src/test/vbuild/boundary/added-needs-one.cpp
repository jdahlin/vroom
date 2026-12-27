// shared: the first inclusion of added-needs.h is another than added.h's, and
// asks for less
#include "added-narrow.h"
int needs_one()
{
    return asked_one();
}
