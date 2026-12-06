/* [ext:clang_vla] an array bound that is no constant expression but reads
   nothing, at namespace scope: clang folds it (a null pointer converted to
   an integer is 0), with a warning, instead of making the array
   variable. */
/* cxx-run-flags: -Wno-gnu-folding-constant */
#include <stdio.h>

int array[(long)(char *)0 + 2];
static_assert(sizeof(array) == 2 * sizeof(int), "");

int main()
{
    array[1] = 5;
    printf("%zu %d\n", sizeof(array) / sizeof(array[0]), array[1]);
    return 0;
}
