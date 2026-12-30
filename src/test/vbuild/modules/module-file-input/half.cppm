module;
#define TWO 2
export module half;
export constexpr int half(int x) { return x / TWO; }
static int counted = half(6);
export int count() { return counted++; }
// the module file's standard is in effect, whatever the options say
static_assert(__cplusplus > 202002L);
int by_edition(int x) { if consteval { return 1; } return x; }
