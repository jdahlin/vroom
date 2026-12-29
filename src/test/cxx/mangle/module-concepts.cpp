/* [impl.clang] a concept attached to a named module has the module's name where a type-constraint names it */
// MANGLE: _ZW1M2ccITkN1NS_2CnIiEEiEvT_
// MANGLE: _ZW1M2eeITkS_2C3IiEiEvT_
// MANGLE: _ZW1M2ffITkS_2C3IiEiEvT_
export module M;
namespace N { export template <class T, class U> concept Cn = true; }
export template <N::Cn<int> T> void cc(T) {}
template void cc(int);
export template <class T, class U> concept C3 = true;
export template <C3<int> T> void ee(T) {}
template void ee(int);
export void ff(C3<int> auto) {}
template void ff(int);
