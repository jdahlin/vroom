/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [namespace.udecl] using-declarations of a namespace's members:
   functions, overloaded by the region's own (/14, <cstdlib>'s
   `using ::abs; long abs(long);`), variables, types, enumerators, a
   repeated one (/9), and one in a block */
int twice(int x) { return 2 * x; }
int counter = 3;
struct Point { int x, y; };
namespace lib {
enum Color { red = 1, green = 2 };
int add(int a, int b) { return a + b; }
}
namespace std2 {
using ::twice;
long twice(long x) { return 3 * x; }
using ::counter;
using ::Point;
using lib::add, lib::green;
using ::twice;
}
int main()
{
    Point p = std2::Point{4, 5};
    if (std2::twice(2) != 4 || std2::twice(2L) != 6)
        return 1;
    if (std2::add(p.x, p.y) != 9 || std2::green != 2)
        return 2;
    std2::counter = 7;
    using lib::add;
    return add(counter, -7);
}
