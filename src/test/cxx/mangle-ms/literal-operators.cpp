// [over.literal]: a literal operator is ??__K and its suffix (as cl.exe names it)
struct Unit { int v; };
Unit operator""_unit(unsigned long long v) { return {static_cast<int>(v)}; }
long double operator""_w(long double v) { return v; }
// MSVC: ??__K_unit@@YA?AUUnit@@_K@Z
// MSVC: ??__K_w@@YAOO@Z
