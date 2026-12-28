// shared: Hidden is a friend before it is declared, after Shown: the
// members of Shown are emitted first
#include "ordered-a.h"
struct Holder {
    friend struct Hidden;
};
struct Shown {
    int a() const;
};
struct Hidden {
    int b() const;
};
int Hidden::b() const
{
    return 1;
}
int Shown::a() const
{
    return 2;
}
