// shared: a file that is not included opens the namespace first; it is this
// file's all the same, with what is defined in it
#include "ordered-beyond.h"
namespace beyond
{
int counted = 4;
int second(int i)
{
    return i + counted;
}
}
