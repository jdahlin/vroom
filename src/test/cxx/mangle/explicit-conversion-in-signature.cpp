/* [abi:expressions]: an explicit conversion in a signature is as written: "cv <type> <expression>"
   of one, "cv <type> _ <expression>* E" of none or several, sc a static_cast; the default
   arguments behind the one written are no part of it (abseil's FormatRawSinkImpl). */
struct sv { constexpr sv() {} constexpr sv(const char *) {} };
struct from { constexpr from(int) {} constexpr from(int, int, int = 3) {} };
template<class T> T val();
template<class T> void take(T, sv = sv());
template<class T> void took(T, from);
template<class T> auto f1(T *p) -> decltype(take(p, sv())) {}
template<class T> auto f2(T *p) -> decltype(take(p, sv("a"))) {}
template<class T> auto f3(T *p) -> decltype(take(p, (sv)"a")) {}
template<class T> auto f4(T *p) -> decltype(take(p, static_cast<sv>("a"))) {}
template<class T> auto f6(T *p) -> decltype(take(p, sv{"a"})) {}
template<class T> auto f7(T *p) -> decltype(took(p, from(1)), 0) { return 0; }
template<class T> auto f8(T *p) -> decltype(took(p, from(1, 2)), 0) { return 0; }
template<class T> auto f9(T *p) -> decltype(took(p, from(1, 2, 4)), 0) { return 0; }
void use(int *p) { f1(p); f2(p); f3(p); f4(p); f6(p); f7(p); f8(p); f9(p); }
// MANGLE: _Z2f1IiEDTcl4takefp_cv2sv_EEEPT_
// MANGLE: _Z2f2IiEDTcl4takefp_cv2svLA2_KcEEEPT_
// MANGLE: _Z2f3IiEDTcl4takefp_cv2svLA2_KcEEEPT_
// MANGLE: _Z2f4IiEDTcl4takefp_sc2svLA2_KcEEEPT_
// MANGLE: _Z2f6IiEDTcl4takefp_tl2svLA2_KcEEEEPT_
// MANGLE: _Z2f7IiEDTcmcl4tookfp_cv4fromLi1EELi0EEPT_
// MANGLE: _Z2f8IiEDTcmcl4tookfp_cv4from_Li1ELi2ELi3EEELi0EEPT_
// MANGLE: _Z2f9IiEDTcmcl4tookfp_cv4from_Li1ELi2ELi4EEELi0EEPT_
