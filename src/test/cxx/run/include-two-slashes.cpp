//% flags -Isrc/test/cxx/run
/* [lex.header]/2: a // in a header-name begins no comment ([impl.clang]).
   Boost.Log's tests include <boost/test/tools//floating_point_comparison.hpp> */
#include <units//forced-include.h> // the comment after it is one

forced::identity_t<int> main() { return 0; }
