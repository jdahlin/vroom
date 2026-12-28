// missed: the second has no typedef after the first, which is in no namespace
#include "named-once.h"
#include "named-once-scoped.h"
namespace other
{
typedef char once_type;
}
namespace n
{
using namespace other;
}
int own = sizeof(n::once_type);
