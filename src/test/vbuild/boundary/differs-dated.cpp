// shared: but the compile alone, a second later, has another time
/* boundary-flags: -fconstexpr-steps=2000000000 */
#include "differs.h"
constexpr unsigned long made = turns(4000000);
extern const char dated[] = __TIME__;
unsigned long when()
{
    return made;
}
