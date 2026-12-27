// No include guard, as <assert.h>: each inclusion defines ADDED_CHECK again
// from ADDED_NO_CHECK as it is then.
#undef ADDED_CHECK
#ifdef ADDED_NO_CHECK
#define ADDED_CHECK(x) 0
#else
#define ADDED_CHECK(x) ((x) ? 0 : added_check_failed())
#endif
#ifndef ADDED_CHECK_DECLARED
#define ADDED_CHECK_DECLARED
int added_check_failed();
#endif
