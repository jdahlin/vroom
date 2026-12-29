// what only friend declarations have named here is declared in the module's unit, then here
#include "befriended.h"
import declared;
#include "declared.h"
int main() {
    Befriended made{2};
    BefriendedInt box{3};
    return all_of_declared(&made, box) + befriended_same(4) == 10 ? 0 : 1;
}
