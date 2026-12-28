// missed: laid out by the pragma
#pragma pack(1)
#include "within-plain.h"
#pragma pack()
unsigned long own_pack_set = sizeof(Plain);
int call_pack_set() { return twice(2); }
