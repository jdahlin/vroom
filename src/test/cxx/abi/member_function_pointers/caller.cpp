/* pointers to member functions across compilers
   ([abi:member-function-pointers]), also x86-64's representation:
   abi-cxx-x86_64 */
#include "shapes.h"
int main()
{
    D d;
    A a;
    if ((a.*pick(1))(3) != 4 || (a.*pick(2))(3) != 104 ||
        (d.*pick(2))(3) != 204)
        return 1;
    if (set(pick(0)) || !set(pick(2)) || !same(pick(2), &A::who) ||
        !same(pick(1), &A::get) || same(pick(1), pick(2)))
        return 2;
    FD second = pick_second(1);
    if (!second || pick_second(0) || (d.*second)(1) != 306 ||
        apply(&d, second, 1) != 306 || apply(&d, &D::get, 1) != 2)
        return 3;
    FA virtual_one = &A::who;
    if ((d.*virtual_one)(0) != 201 || apply(&d, virtual_one, 0) != 201)
        return 4;
    return 0;
}
