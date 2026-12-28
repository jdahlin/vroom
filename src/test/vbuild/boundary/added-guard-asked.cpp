// shared: a file read here asks for the guard of one of added.h's that the
// unit has not reached, and then reaches it
#include "added-guard-many.h"
#ifndef ADDED_GUARD_MARK_H
#error the file was reached
#endif
int added_guard_asked() { return GuardFirst().value; }
