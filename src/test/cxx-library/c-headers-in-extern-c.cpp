// <math.h> and <stdlib.h> in a linkage-specification of C: their overloads and templates have C++'s (cJSON)
extern "C" {
#include <math.h>
#include <stdlib.h>
}

int main()
{
    if (div(7L, 2L).quot != 3 || div(7, 2).rem != 1)
        return 1;
    if (abs(-2L) != 2 || abs(-1.5) != 1.5 || sqrt(4.0f) != 2)
        return 2;
    return isnan(pow(2, 0.5f)) ? 3 : 0;
}
