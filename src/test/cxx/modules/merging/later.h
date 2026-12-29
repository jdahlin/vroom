#ifndef LATER_H
#define LATER_H
struct Later { int a, b; };
template <class T> struct LaterBox { T held; };
enum class LaterEnum : int { two = 2 };
extern int later_count;
inline int later_sum(const Later &l) { return l.a + l.b; }
template <class T> T later_same(T t) { return t; }
#endif
