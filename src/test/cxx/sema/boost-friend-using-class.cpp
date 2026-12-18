// Boost boost/program_options/eof_iterator.hpp:74 and
// boost/token_iterator.hpp:45: friend class iterator_core_access where
// iterator_core_access is introduced into the enclosing namespace via a
// using-declaration.
// EXPECT: pass
namespace inner {
class Access;
}

namespace outer {
using inner::Access;
class C {
    friend class Access;
    int x = 42;
};
} // namespace outer

namespace inner {
class Access {
public:
    static int read(const outer::C &c) { return c.x; }
};
} // namespace inner

int main()
{
    outer::C c;
    return inner::Access::read(c) == 42 ? 0 : 1;
}
