/* the preprocessor's errors in C++, at clang's places */
#if 1 +
#endif
#if "a"
#endif
#if 1 / 0
#endif
#line x
#define F(a) a
int x = F(1, 2);
#define S(a) #b
#frob
#include nope
#undef defined
