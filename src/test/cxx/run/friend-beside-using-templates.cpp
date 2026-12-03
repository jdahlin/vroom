/* A hidden friend operator<< in a namespace where using-declarations bind
   operator<< to another namespace's function templates (LLVM's
   LLVM_ENABLE_BITMASK_ENUMS_IN_NAMESPACE beside Error's friend). */
#include <stdio.h>

namespace lib {
namespace detail {
template <typename E> E operator<<(E e, unsigned n)
{
    return static_cast<E>(static_cast<unsigned>(e) << n);
}
} // namespace detail
using ::lib::detail::operator<<;

struct Out {
    int sum = 0;
};
class Value {
    int v;

public:
    explicit Value(int x) : v(x) {}
    friend Out &operator<<(Out &o, const Value &x)
    {
        o.sum += x.v;
        return o;
    }
};
enum class Bits : unsigned { one = 1 };
} // namespace lib

int main()
{
    lib::Out o;
    o << lib::Value(3) << lib::Value(4);
    lib::Bits b = lib::Bits::one << 3u;
    printf("%d %u\n", o.sum, static_cast<unsigned>(b));
    return 0;
}
