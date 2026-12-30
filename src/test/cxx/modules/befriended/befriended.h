#ifndef BEFRIENDED_H
#define BEFRIENDED_H
struct Friendly {
    friend struct Befriended;
    template <class T> friend class BefriendedBox;
    friend int befriended_sum(int a, int b);
    template <class T> friend T befriended_same(T t);
};
#endif
