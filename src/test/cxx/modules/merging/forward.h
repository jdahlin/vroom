#ifndef FORWARD_H
#define FORWARD_H
struct Later;
template <class T> struct LaterBox;
enum class LaterEnum : int;
extern int later_count;
int later_sum(const Later &l);
template <class T> T later_same(T t);
#endif
