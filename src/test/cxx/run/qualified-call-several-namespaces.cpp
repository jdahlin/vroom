// A qualified call and a using-declaration whose name's functions are in
// several namespaces the using-directives nominate ([namespace.qual]/2).
namespace Ints {
int f(int) { return 1; }
}
namespace Floats {
int f(float) { return 2; }
}
namespace Numbers {
using namespace Ints;
using namespace Floats;
}
namespace Numbers2 {
using Numbers::f;
}
int main()
{
    int i = 0;
    float x = 0;
    if (Numbers::f(i) != 1 || Numbers::f(x) != 2)
        return 1;
    if (Numbers2::f(i) != 1 || Numbers2::f(x) != 2)
        return 2;
    return 0;
}
