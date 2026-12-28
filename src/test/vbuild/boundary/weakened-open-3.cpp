// no-server: the pragma would be in effect without its file
#include "weakened-open.h"
int named();
int own3() { return named(); }
