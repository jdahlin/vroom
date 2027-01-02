/* #pragma vroom contains: the #include behind it is run where a file has one of the names */
#include "contained/before.h"
#include "contained/library/parts.h"

#if !defined HAS_QUALIFIED || !defined HAS_OPENED || !defined HAS_LITERAL ||   \
    !defined HAS_REPLACEMENT || !defined HAS_WHOLE
#error "what this file names is there"
#endif
#if defined HAS_MENTIONED || defined HAS_UNUSED
#error "what it does not name is not"
#endif
#ifdef HAS_LATER
#error "nor is what only a later file names"
#endif

#include "contained/later.h"
namespace around
{
#ifndef HAS_NESTED
#error "a header within braces is looked at with the file around it"
#endif
#include "contained/within-braces.h"
} // namespace around

qualified::alpha a = 1;
whole::anything e = 4;
using namespace opened;
beta b = 2;
#define TEXT(...) #__VA_ARGS__
static_assert(sizeof TEXT(12q) == 4); // (the library's would be a literal's suffix)
DELTA d = 3;
int gamma = around::from_nested + from_later;
int main()
{
}
