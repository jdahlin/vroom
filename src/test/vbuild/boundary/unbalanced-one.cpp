// no-server: what is between is within a pragma that no file includes it in
#include "unbalanced-begin.h"
struct One { char kind; long value; };
#include "unbalanced-end.h"
unsigned long own_one = sizeof(One);
