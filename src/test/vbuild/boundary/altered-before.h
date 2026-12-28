#ifndef ALTERED_BEFORE_H
#define ALTERED_BEFORE_H
extern "C" int linked_before();
static int static_before();
namespace hiding
{
int outer(int *);
}
#endif
