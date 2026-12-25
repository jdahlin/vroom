// [namespace.qual]/2: a namespace reached again through a using-directive adds
// nothing; cyclic directives end; the inline namespace set is searched with
// its namespace; a diamond reaching one declaration finds it once (not
// ambiguous); a using-directive is followed only when the namespace itself
// declares nothing of the name.
namespace cyc_a {
}
namespace cyc_b {
using namespace cyc_a;
int in_b_only() { return 1; }
int from_a() { return 20; }
}
namespace cyc_a {
using namespace cyc_b;
}

namespace outer {
inline namespace v1 {
int version() { return 3; }
}
namespace inner {
int hidden() { return 4; }
}
using namespace inner;
}

namespace base {
int shared() { return 5; }
}
namespace left {
using namespace base;
}
namespace right {
using namespace base;
}
namespace top {
using namespace left;
using namespace right;
}

namespace one {
int f() { return 6; }
}
namespace own {
using namespace one;
int f() { return 8; }
}

int main()
{
    if (cyc_a::in_b_only() != 1)
        return 1;
    if (cyc_a::from_a() != 20)
        return 2;
    if (outer::version() != 3)
        return 3;
    if (outer::hidden() != 4)
        return 4;
    if (top::shared() != 5)
        return 5;
    if (own::f() != 8)
        return 6;
    return 0;
}
