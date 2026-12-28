// no-server: the pragma would be in effect without its file
#include "packed-plain.h"
struct Own2 {
    char c;
    int i;
};
int own2 = sizeof(Own2);
