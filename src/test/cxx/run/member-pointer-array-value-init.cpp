// [dcl.init]/6, [abi:data-member-pointers]: an omitted array member of pointers to data members is
// null in every element, whatever the pointer's size (4 bytes in the Microsoft ABI, 8 in MinGW's and
// Itanium's)
struct C {
    int v;
};
struct A {
    int C::*p[2];
    int tail;
};
A make()
{
    A x = {};
    return x;
}

int main()
{
    A a = make();
    if (a.p[0] != nullptr || a.p[1] != nullptr || a.tail != 0)
        return 1;
    return 0;
}
