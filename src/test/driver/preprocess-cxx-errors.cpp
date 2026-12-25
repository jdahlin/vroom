// errors clang gives in the preprocessor
#define A(...) __VA_OPT__
#define B(...) __VA_OPT__(## x)
#define C(...) __VA_OPT__(__VA_OPT__())
#if 1, 2
#endif
#if __has_builtin("x")
#endif
