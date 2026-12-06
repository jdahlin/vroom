// [class.copy.ctor]/14: the copy of an empty class reads nothing, so an
// object that is not usable in constant expressions, designated through a
// reference parameter, may be its source
#include <stdio.h>

struct E1 {
} e1;
struct E3 : E1 {
} e3;

template <typename E> constexpr int copy(E &a, int kind)
{
    switch (kind) {
    case 0: {
        E e(a);
        return 1;
    }
    case 1: {
        E e;
        e = a;
        return 2;
    }
    }
    return 0;
}
constexpr int t1 = copy(e1, 0);
constexpr int t2 = copy(e1, 1);
constexpr int t3 = copy(e3, 0);

int main()
{
    printf("%d %d %d\n", t1, t2, t3);
    return 0;
}
