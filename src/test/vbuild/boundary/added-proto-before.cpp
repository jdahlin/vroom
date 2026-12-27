// shared: a macro that added-first.h defines unless it is defined, which the
// unit has the same from a header included before
#include "added-proto.h"
#include "added-first.h"
#ifdef ADDED_PROTO
int proto_before = first_part();
#endif
