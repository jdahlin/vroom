// shared: a list expanded twice, with two macros of the unit's, which reads
// it itself each time (what added.h's expansion declared is not the unit's)
#define ADDED_ITEM(name, value) name = value,
enum Colour {
#include "added-list.h"
};
#undef ADDED_ITEM
#define ADDED_ITEM(name, value) #name,
const char *const names[] = {
#include "added-list.h"
};
