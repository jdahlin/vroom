// __attribute__((cleanup)) naming a function of a header, its only use
#include "cleanup-header-function.h"
int cleaned;
template <class T> void scoped(T n)
{
    __attribute__((cleanup(count_cleanup_in_template))) int x = n;
}
int main()
{
    {
        __attribute__((cleanup(count_cleanup))) int a = 1;
        __attribute__((cleanup(count_cleanup_inline))) int b = 2;
    }
    scoped(3);
    return cleaned != 321;
}
