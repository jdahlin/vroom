//% flags --target=x86_64-pc-windows-msvc
/* no register order of its own on this target */
#define NONE __attribute__((preserve_none))
NONE long one(long);
long i(long a) { return one(a); }
#if __has_attribute(preserve_none) || __has_c_attribute(clang::__preserve_most__)
#error "a header would use them"
#endif
