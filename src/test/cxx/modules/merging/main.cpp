// [basic.def.odr]/13: the global module's declarations of a header, in every unit that has it, are one entity's
import right;
#include "common.h"
import left;
import whole;
extern "C" int c_function(int n) { return n + 1; }
int forward_first();
int main() {
    Shared s = make_left();
    if (take(s) != 14) return 1;
    if (unbox(boxed()) != 10) return 2;
    if (depth(inner()) != 5) return 3;
    if (bump() != 2 || lib::counter != 1) return 4;
    if (row_2() != 2 || lib::c_function(1) != 2) return 5;
    if (forward_first() != 13) return 7;
    if (given::opened(given::Gift{4}) != 4) return 8;
    Box<word> b{7};
    return b.get() == 7 ? 0 : 6;
}
