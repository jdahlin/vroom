/* ... and a file that names nothing reads nothing, also behind one that did */
#include "contained/before.h"
#include "contained/library/parts.h"
#if defined HAS_QUALIFIED || defined HAS_OPENED || defined HAS_LITERAL ||      \
    defined HAS_LATER || defined HAS_NESTED || defined HAS_UNUSED || \
    defined HAS_WHOLE
#error "it names nothing"
#endif
#include "contained/later.h"
#ifndef HAS_LATER
#error "but for what later.h does"
#endif
int main()
{
}
