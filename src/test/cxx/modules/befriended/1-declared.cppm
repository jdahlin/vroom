module;
#include "declared.h"
export module declared;
export int all_of_declared(BefriendedPointer p, BefriendedInt b) {
    return befriended_sum(p->n, b.held) + befriended_same(1);
}
