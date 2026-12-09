#include <stdio.h>

#include "shared.h"

int main()
{
    Tail t = tail_next(Tail{1.5L, 100, 200, 3});
    Head h = head_next(Head{7, 8, 9, 2.25L});
    printf("%d %u %u %u\n", static_cast<int>(t.l * 4), t.k, t.j, t.i);
    printf("%d %u %u %u\n", static_cast<int>(h.l * 4), h.k, h.j, h.i);
}
