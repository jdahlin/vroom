// missed: call<n::T> in the header calls n::f(S); with this file n::f(T) is
// the better function at the end of the translation unit
namespace n
{
int f(T) { return 7; }
} // namespace n
int missed() { return use(); }
