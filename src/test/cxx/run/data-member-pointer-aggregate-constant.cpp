/* [basic.start.static]/2, [abi:data-member-pointers]: constant initialization
   of an aggregate that holds data member pointers: a member nothing
   initializes is the null pointer, which is -1, not zero bits. */
struct A {
    int a;
    int b;
    long c;
};

struct Holder {
    int x;
    int A::*p;
    long y;
};

Holder h1 = {1, &A::b, 2};
Holder h2 = {3};
Holder h3 = {};
int A::*arr[3] = {&A::a};
struct Pair {
    int A::*q[2];
    int z;
} pair = {{nullptr, &A::a}, 5};
struct Mixed {
    int A::*p;
    void (A::*g)();
} mixed = {};

int main()
{
    A obj = {10, 20, 30};
    if (h1.x != 1 || obj.*h1.p != 20 || h1.y != 2)
        return 1;
    if (h2.x != 3 || h2.p != nullptr || h2.y != 0)
        return 2;
    if (h3.x != 0 || h3.p != nullptr || h3.y != 0)
        return 3;
    if (obj.*arr[0] != 10 || arr[1] != nullptr || arr[2] != nullptr)
        return 4;
    if (pair.q[0] != nullptr || pair.q[1] == nullptr || obj.*pair.q[1] != 10 ||
        pair.z != 5)
        return 5;
    if (mixed.p != nullptr || mixed.g != nullptr)
        return 6;
    return 0;
}
