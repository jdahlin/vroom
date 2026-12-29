module;
#ifdef NEVER
#include <none>
#endif
#include "values.h"

module list;
import :node;
import :sort;
struct Later { int value; Later *next; };
void order() { ordered(first); Later *later = nullptr; ordered(later); }
