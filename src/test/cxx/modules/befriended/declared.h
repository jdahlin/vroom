#ifndef DECLARED_H
#define DECLARED_H
struct Befriended;
typedef Befriended *BefriendedPointer;
struct Befriended { int n; };
template <class T> class BefriendedBox;
typedef BefriendedBox<int> BefriendedInt;
template <class T> class BefriendedBox { public: T held; };
inline int befriended_sum(int a, int b) { return a + b; }
template <class T> T befriended_same(T t) { return t; }
#endif
