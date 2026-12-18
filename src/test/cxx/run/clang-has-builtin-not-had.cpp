// A builtin __has_builtin claims is one the front end compiles: libc++ takes
// its fallback for the ones it does not have.
#if __has_builtin(__is_trivially_equality_comparable)
static bool equality(void)
{
    return __is_trivially_equality_comparable(int);
}
#else
static bool equality(void) { return true; }
#endif
#if __has_builtin(__is_trivially_relocatable)
static bool relocatable(void) { return __is_trivially_relocatable(int); }
#else
static bool relocatable(void) { return true; }
#endif

/* names only C++ asks, which the C preprocessor's C tables did not have */
#if !__has_attribute(gnu_inline) || !__has_attribute(__guarded_by__)
#error "an attribute the front end has is not claimed"
#endif
#if !__has_cpp_attribute(gnu::gnu_inline)
#error "a scoped attribute the front end has is not claimed"
#endif

int main(void) { return !(equality() && relocatable()); }
