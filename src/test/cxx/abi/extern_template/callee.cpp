#define UNIT 20
#include "shared.h"

static int calls;
int next() { return ++calls; }

template struct Library<int>;
