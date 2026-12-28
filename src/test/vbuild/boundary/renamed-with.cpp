// shared: ... and this does
#include "renamed-macro.h"
#include "renamed-late.h"
int with_macro()
{
    return size_in_late();
}
