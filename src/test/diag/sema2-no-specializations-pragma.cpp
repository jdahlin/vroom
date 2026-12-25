/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [impl.clang]: -Winvalid-specialization, an error by default, is what the
   options and the pragmas make of it: libc++ specializes its own enable_if
   so */
template <bool, class T = void>
struct [[clang::no_specializations("not yours")]] enable_if {};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-specialization"
template <class T> struct enable_if<true, T> {
    typedef T type;
};
#pragma clang diagnostic pop
enable_if<true, int>::type one = 1;
template <> struct enable_if<false, int> {};
#pragma clang diagnostic warning "-Winvalid-specialization"
template <> struct enable_if<false, long> {
    typedef long type;
};
/* (declared all the same) */
enable_if<false, long>::type two = 2;
