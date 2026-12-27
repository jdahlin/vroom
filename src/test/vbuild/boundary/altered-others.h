#ifndef ALTERED_OTHERS_H
#define ALTERED_OTHERS_H
#include "altered-base.h"
using n::brought;
using n::Brought;
using namespace n;
namespace again = n;
namespace unknown
{
}
int spelled(int, int = 3);
__attribute__((weak)) int weak_function();
extern int weak_variable __attribute__((weak));
inline int made_inline();
namespace n
{
int removed(A &) = delete;
int doubtful(A, char);
bool operator!=(Left, Right);
} // namespace n
int weak_called() __attribute__((weak));
extern int weak_defined __attribute__((weak));
extern template struct Elsewhere<int>;
template <class T = int> struct Defaulted;
template <> int specialized(int);
Guided(int) -> Guided<char>;
#endif
