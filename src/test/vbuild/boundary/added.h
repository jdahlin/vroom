// The file vbuild gives the compiles of the `added` build (vbuild_prefix):
// no command names it, and each unit has of it what it includes itself.
#include "added-a.h"
#include "added-b.h"
#include "added-c.h"
#include "added-check.h"
#define ADDED_ITEM(name, value) name##_listed = value,
enum AddedListed {
#include "added-list.h"
};
#undef ADDED_ITEM
#define ADDED_WIDTH 1
#include "added-target.h"
#undef ADDED_WIDTH
#include "added-first.h"
#include "added-second.h"
#include "added-proto.h"
#include "added-wide.h"
#include "added-narrow.h"
#include "added-guard-user.h"
