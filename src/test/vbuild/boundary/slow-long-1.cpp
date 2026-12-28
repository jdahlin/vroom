// shared: when nothing disturbs it
/* boundary-flags: -fconstexpr-steps=2000000000 */
#include "slow.h"
constexpr unsigned long made = turns(4000001);
unsigned long long_1()
{
    return made;
}
