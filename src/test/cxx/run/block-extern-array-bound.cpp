// [dcl.array]/8: a block-scope extern declaration of a namespace's array
// that gives a bound the namespace's declaration omits (or omits one it
// gives) has that type in the block only; it is the same object.
#include <stdio.h>
namespace N {
extern int y[];
int x[10];
int g()
{
    extern int y[4];
    y[2] += 5;
    return sizeof(y) + y[2];
}
int h()
{
    extern int x[];
    x[3] = 7;
    return x[3];
}
int y[] = {1, 2, 3, 4};
} // namespace N
int main()
{
    int a = N::g(), b = N::h();
    printf("%d %d %d %d\n", a, b, N::y[2], N::x[3]);
    return a != 24 || b != 7 || N::y[2] != 8 || N::x[3] != 7;
}
