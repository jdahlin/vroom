/* a C++ error quotes its source line with a caret: the line a #line numbers,
   and a failed static_assert of a one-token condition at its place */
struct S {
    int a;
};
int f(S *s)
{
    return s.a;
}
#line 100 "virtual.h"
static_assert(false, "no");
