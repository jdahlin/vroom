/* A member allocation function with a default argument after its first
   parameter (LLVM's yaml::Node::operator new(size_t, BumpPtrAllocator &,
   size_t Alignment = 16)), and a mutable bit-field
   (ConstantDataVector::IsSplatSet). */
#include <stdio.h>

struct Arena {
    char bytes[256];
    unsigned used = 0;
    unsigned last_align = 0;
    void *get(unsigned long n, unsigned long align)
    {
        last_align = static_cast<unsigned>(align);
        used = static_cast<unsigned>((used + align - 1) & ~(align - 1));
        void *p = bytes + used;
        used += static_cast<unsigned>(n);
        return p;
    }
};

struct Node {
    int value;
    mutable bool cached : 1;
    mutable bool flag : 1;
    explicit Node(int v) : value(v), cached(false), flag(false) {}
    void *operator new(unsigned long size, Arena &a,
                       unsigned long align = 16) noexcept
    {
        return a.get(size, align);
    }
    void operator delete(void *, Arena &, unsigned long) noexcept {}
    void operator delete(void *) noexcept {}
    int get() const
    {
        cached = true;
        return value;
    }
};

int main()
{
    Arena a;
    Node *n = new (a) Node(5);
    unsigned first = a.last_align;
    Node *m = new (a, 8) Node(6);
    printf("%d %d %u %u %d\n", n->get(), m->get(), first, a.last_align,
           static_cast<int>(n->cached));
    return 0;
}
