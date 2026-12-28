// missed: laid out by the pragma
#pragma pack(push, 1)
#include "within-plain.h"
#pragma pack(pop)
unsigned long own_pack_pushed = sizeof(Plain);
int call_pack_pushed() { return twice(2); }
