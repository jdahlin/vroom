/* cxx-run-flags: -std=c++11 */
/* using typename over a typedef-name of the same class binds the class
   (CodeRabbit on #1208). */
namespace N { struct T { int x; }; }
typedef N::T T;
using typename N::T;
int main()
{
    struct T t = {3};
    return t.x - 3;
}
