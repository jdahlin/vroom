// after: compiled when the first server was killed
/* boundary-flags: -fconstexpr-steps=2000000000 */
#include "slow.h"
unsigned long after()
{
    return 1;
}
