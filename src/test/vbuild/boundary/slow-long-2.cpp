// shared: when nothing disturbs it
/* boundary-flags: -fconstexpr-steps=2000000000 */
#include "slow.h"
constexpr unsigned long made = turns(4000002);
unsigned long long_2()
{
    return made;
}
