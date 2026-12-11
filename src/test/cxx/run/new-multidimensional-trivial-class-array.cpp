// [expr.new]/6: new of an array of arrays of a class with a trivial
// default constructor allocates the elements, left uninitialized
#include <stdio.h>
struct foo { int a, b; };
typedef foo y[2][3];
int main() {
    foo (*p)[3] = new y;
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++) {
            p[i][j].a = i;
            p[i][j].b = j;
        }
    int sum = 0;
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++)
            sum += p[i][j].a * 10 + p[i][j].b;
    delete[] p;
    printf("%d\n", sum);
    return sum != 36;
}
