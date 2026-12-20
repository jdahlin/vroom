/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.pre]/1: "A class is a type": variables, data members, return
   types of class type, named by a type-name, an elaborated-type-specifier
   or the class-specifier itself */
struct S {
    int x;
};
S s;
struct S t;
struct T {
    int y;
} u, v;
S f();
struct E e2();
struct O {
    S member;
    struct I {
        int i;
    } inner;
};
namespace N {
S n;
struct S {
};
S m;
}
int main()
{
    return 0;
}
