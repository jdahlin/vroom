/* diag-vxx-flags: -std=c++20 */
// [dcl.type.class.deduct]/1: only an initializing declaration deduces the class.
template <class T = int> struct Box {
    Box(T = 0) {}
};
extern Box absent;
