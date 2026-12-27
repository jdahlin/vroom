// no-server: the pragma would be in effect without its file
#include "packed-plain.h"
struct Own1 {
    char c;
    int i;
};
int own1 = sizeof(Own1);
