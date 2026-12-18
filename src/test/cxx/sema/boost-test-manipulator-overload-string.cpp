// Boost.Test utils/lazy_ostream.hpp: operator<<(lz const&, R& (*)(S&)) is no
// candidate for a string literal; the call is not refused ([temp.deduct.call]/4).
// EXPECT: pass
#include <ostream>
namespace ns {
struct lz { };
template<class P, class T> struct impl : lz { };
template<class R,class S> impl<lz,R&(*)(S&)> operator<<(lz const& prev, R& (*man)(S&));
void f(std::ostream& o, unsigned long n) { o << "Running " << n; }
}
