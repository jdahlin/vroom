/* [dcl.ptr]/1: decltype ( expression ) :: * is a pointer to member, a
   parameter's declarator in parentheses, not the start of parameters
   ([dcl.ambig.res]/3): a member function and a constructor take one. */
#include <stdio.h>

struct inner {
    int func()
    {
        return 7;
    }
};

struct holder {
    int (decltype(inner())::*pm)();
    holder(int (decltype(inner())::*n)()) : pm(n) {}
    int call(inner &i, int (decltype(inner())::*other)())
    {
        return (i.*pm)() + (i.*other)();
    }
};

int main()
{
    holder h(&inner::func);
    inner i;
    printf("%d\n", h.call(i, &inner::func));
    return 0;
}
