/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [class.dtor]/15, [temp.inst]: a local variable of an instantiated body
   invokes its destructor, which is defined though no constructor of its class
   was called (aggregate initialization) */
int freed;

struct Heap {
    template <class P> void drop(P)
    {
        ++freed;
    }
};

template <class H, class P> struct Guard {
    H &heap;
    P pointer;
    ~Guard()
    {
        if (pointer)
            heap.drop(pointer);
    }
};

template <class A> struct Reuse {
    A &heap;
    template <class Arg> void operator()(Arg &&value)
    {
        int node = value;
        Guard<A, int *> guard{heap, &node};
        if (node > 1)
            guard.pointer = nullptr;
        auto deduced = Guard<A, char *>{heap, nullptr};
    }
};

int main()
{
    Heap heap;
    Reuse<Heap> reuse{heap};
    reuse(1);
    reuse(2);
    return freed != 1;
}
