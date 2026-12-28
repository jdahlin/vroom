// missed: declared with C linkage
extern "C" {
#include "within-plain.h"
}
unsigned long own_linkage = sizeof(Plain);
int call_linkage() { return twice(2); }
