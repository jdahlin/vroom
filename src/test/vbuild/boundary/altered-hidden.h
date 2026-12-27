#ifndef ALTERED_HIDDEN_H
#define ALTERED_HIDDEN_H
int outer(int);
namespace hiding
{
template <class T>
concept Outer = requires(T t) { outer(t); };
}
#endif
