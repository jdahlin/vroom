module;
#include "values.h"
#define STEP 2
module list;
import :node;
void add(int value) { static Node made{}; made = {larger(value, STEP), first}; first = &made; }
