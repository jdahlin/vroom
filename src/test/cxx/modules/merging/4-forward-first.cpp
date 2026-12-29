// what is defined in a header the module has too was declared before that header
#include "forward.h"
#include "later.h"
import later;
int later_count = 4;
int forward_first() { return all_of_later({1, 2}, {3}); }
