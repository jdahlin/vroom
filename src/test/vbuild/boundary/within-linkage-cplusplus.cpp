// shared: the language it has anyway
extern "C++" {
#include "within-plain.h"
}
unsigned long own_linkage_cplusplus = sizeof(Plain);
int call_linkage_cplusplus() { return twice(2); }
