// missed: a name in the file is a macro where it is included
#define twice thrice
#include "added-a.h"
int four = a::thrice(2);
