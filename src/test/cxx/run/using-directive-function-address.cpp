// [namespace.udir]/6, [over.over]: the functions of a namespace nominated by a
// using-directive and those of the namespace using it are one overload set; a
// use of the name as an address picks the one of the target's type
// (llvm's createMachOStreamer registered by AArch64MCTargetDesc.cpp).
namespace lib {
int create(int a, int b, int c, bool d, bool e = false);
}
using namespace lib;

static int create(int a, int b, int c)
{
    return create(a, b, c, false, true);
}

namespace lib {
int create(int a, int b, int c, bool d, bool e)
{
    return a + b + c + d * 10 + e * 100;
}
} // namespace lib

typedef int (*Short)(int, int, int);
typedef int (*Long)(int, int, int, bool, bool);

static Short registered_short;
static Long registered_long;
static void reg(Short f) { registered_short = f; }
static void reg_long(Long f) { registered_long = f; }

int main()
{
    reg(create);
    reg_long(&create);
    Short s = create;
    if (registered_short(1, 2, 3) != 106)
        return 1;
    if (registered_long(1, 2, 3, true, false) != 16)
        return 2;
    if (s != registered_short)
        return 3;
    return 0;
}
