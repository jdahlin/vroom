/* diag-vxx-flags: -std=c++20 */
/* code the default analysis has no rule for yet: the option that selects the other one is named once, after all */
typedef float a __attribute__((objc_gc(2, 2)));
typedef float b __attribute__((objc_gc(3, 3)));
