/* diag-vxx-flags: -std=c++20  */
/* [namespace.def]/7: functions of an inline namespace, defined or befriended through the enclosing one, which
   declares the name too: valid, and refused as not analysed yet, never as ill-formed */
namespace lib {
inline namespace v1 {
struct S { int v = 0; };
S &put(S &, const char *);
template <class T> int count(T *);
}
S &put(S &, const wchar_t *);
template <class T> int count(T);
}
struct Other { friend lib::S &lib::put(lib::S &, const char *); };
lib::S &lib::put(S &s, const char *) { return s; }
lib::S &lib::put(S &s, const wchar_t *) { return s; }
template <class T> int lib::count(T *) { return 3; }
template <class T> int lib::count(T) { return 4; }
