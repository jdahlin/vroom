// no-server: the pragma would be in effect without its file
#include "weakened-plain.h"
int named();
int own2() { return named(); }
