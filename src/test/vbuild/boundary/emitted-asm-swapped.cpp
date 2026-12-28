// shared: assembly at file scope is its header's, in the order the unit includes them
#include "emitted-asm-second.h"
asm(".globl from_unit\nfrom_unit = 5");
#include "emitted-asm-first.h"
