// shared: each undone before it
#pragma pack(push, 1)
#pragma GCC visibility push(hidden)
#pragma GCC visibility pop
#pragma pack(pop)
namespace own {}
#include "within-plain.h"
unsigned long own_undone = sizeof(Plain);
int call_undone() { return twice(2); }
