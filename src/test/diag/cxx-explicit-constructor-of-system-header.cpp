/* diag-vxx-flags: -std=c++20 -fsyntax-only -D__GLIBCXX__=20100000L */
/* [impl.clang]: a system header's std::vector with an explicit default
   constructor initializes an element no clause does; #pragma system_header
   says so in a file that the main file includes, itself too */
#ifdef HEADER
#pragma clang system_header
namespace std {
namespace debug {
template <class T> struct vector {
    explicit vector() {}
};
} // namespace debug
} // namespace std
template <class T> struct Other {
    explicit Other() {}
};
#else
#define HEADER
#include "cxx-explicit-constructor-of-system-header.cpp"
struct {
    int a;
    std::debug::vector<int> of;
} fine = {1};
struct {
    int a;
    Other<int> of;
} refused = {1};
std::debug::vector<int> also_refused = {};
#endif
