/* diag-flags: -Wunused-macros */
#define UNUSED 1
#define BY_IFDEF 1
#define BY_DEFINED 1
#define BY_EXPANSION 1
#define AGAIN 1
#define AGAIN 1
#define UNDONE 1
#undef UNDONE
#define FN(x) x
#ifdef BY_IFDEF
#endif
#if defined BY_DEFINED
#endif
int x = BY_EXPANSION;
#pragma clang diagnostic ignored "-Wunused-macros"
#define QUIET 1
#pragma clang diagnostic error "-Wunused-macros"
#define LOUD 1
