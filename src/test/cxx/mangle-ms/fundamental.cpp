// Namespace-scope fundamental types, overloads and qualifiers.
void flags(bool, char, signed char, unsigned char, short, unsigned short) {}
long integers(int, unsigned, long, unsigned long, long long, unsigned long long) { return 0; }
double floating(float, double, long double) { return 0; }
void characters(wchar_t, char16_t, char32_t) {}
namespace outer { namespace inner { int count; extern const int fixed = 1; } }

// MANGLE: ?count@inner@outer@@3HA
// MANGLE: ?fixed@inner@outer@@3HB
// MANGLE: ?flags@@YAX_NDCEFG@Z
// MANGLE: ?integers@@YAJHIJK_J_K@Z
// MANGLE: ?floating@@YANMNO@Z
// MANGLE: ?characters@@YAX_W_S_U@Z
