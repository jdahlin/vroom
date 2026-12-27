// shared: the unit is without the guard of a file that it does not include
#ifdef ADDED_GUARD_USER_H
int added_guard_undefined() { return 1; }
#else
int added_guard_undefined() { return 2; }
#endif
#if !defined(ADDED_GUARD_MARK_H)
int added_guard_neither() { return 3; }
#endif
