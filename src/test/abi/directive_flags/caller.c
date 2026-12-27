//% flags -DEXPECT=42
//% requires abi=lp64
//% xfail bug=T-0 when=os:nowhere
/* caller and callee each take their own `//%` flags (src/bin/vtest/directive.h) */
#include <stdio.h>
int scaled(int x);
int main(void)
{
    printf("%d\n", scaled(21) == EXPECT ? 0 : 1);
    return 0;
}
