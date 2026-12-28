module;
#include "later.h"
export module later;
export int all_of_later(Later l, LaterBox<int> b) {
    return later_sum(l) + b.held + static_cast<int>(LaterEnum::two) + later_count + later_same(1);
}
