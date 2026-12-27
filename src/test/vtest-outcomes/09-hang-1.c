/* vtest-outcome: TIMEOUT */
/* vtest-timeout-ms: 2000 */
#include <unistd.h>

int main(void)
{
    for (;;)
        pause();
}
