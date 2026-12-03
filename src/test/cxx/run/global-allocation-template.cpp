/* Global allocation and deallocation function templates (LLVM's
   operator new(size_t, BumpPtrAllocatorImpl<...> &)): a placement new
   deduces the template's arguments from its placement arguments; the
   usual new and delete are unchanged beside them. */
#include <stdio.h>
#include <stdlib.h>

template <int N> struct Pool {
    char bytes[N * 16];
    int used = 0;
    void *get(unsigned long n)
    {
        void *p = bytes + used;
        used += static_cast<int>((n + 15) & ~15ul);
        return p;
    }
};

template <int N> void *operator new(unsigned long size, Pool<N> &pool)
{
    return pool.get(size);
}
template <int N> void operator delete(void *, Pool<N> &) {}

struct Point {
    int x, y;
    Point(int a, int b) : x(a), y(b) {}
};

int main()
{
    Pool<4> pool;
    Point *p = new (pool) Point(3, 4);
    Point *q = new (pool) Point(5, 6);
    int *heap = new int(7);
    printf("%d %d %d %d %d %d\n", p->x, p->y, q->x, q->y, pool.used, *heap);
    delete heap;
    return 0;
}
