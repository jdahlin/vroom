/* __builtin_classify_type and __builtin_constant_p are their argument's type and constness: the argument is not
   evaluated, whatever it would do (glibc's <tgmath.h> asks for the class of a volatile object) */
#include <stdio.h>

volatile float number = 4;
int calls;

static int called(void)
{
    return ++calls;
}

int main(void)
{
    int i = 0;
    printf("%d %d %d\n", __builtin_classify_type(number), __builtin_classify_type(called()),
           __builtin_classify_type(i++));
    printf("%d %d\n", __builtin_constant_p(called()), __builtin_constant_p(i++));
    printf("%d %d\n", i, calls);
    return 0;
}
