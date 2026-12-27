#ifndef ALTERED_BASE_H
#define ALTERED_BASE_H
int plain();
int linked_before();
int static_before();
int spelled(int, int);
int spelled(long);
int weak_function();
extern int weak_variable;
int made_inline();

namespace n
{
inline int brought(double)
{
    return 1;
}
inline int directed = 1;
struct Brought {
    int value;
};
struct A {
};
int removed(const A &);
int doubtful(A, long);
struct Left {
    operator int() const
    {
        return 7;
    }
};
struct Right {
    operator int() const
    {
        return 7;
    }
};
bool operator==(Left, Right);
} // namespace n
inline int brought(long)
{
    return 2;
}

template <class T>
concept Removes = requires(T &t) { removed(t); };
template <class T>
concept Doubts = requires(T &t) { doubtful(t, 1); };

template <class T> struct Elsewhere {
    int value()
    {
        return 1;
    }
};
template <class T> struct Here {
    int value()
    {
        return 1;
    }
};
template <class T> struct Defaulted {
    int value;
};
template <class T> int specialized(T)
{
    return 1;
}
template <class T> struct Guided {
    Guided(T)
    {
    }
    int size()
    {
        return sizeof(T);
    }
};

#endif
