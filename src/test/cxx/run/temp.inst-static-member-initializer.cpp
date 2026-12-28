/* [temp.inst]/3: a class template's implicit instantiation does not
   instantiate the in-class initializers of its static data members: each
   waits for a use, after which T may have been completed */
int registered;
int enter(int v)
{
    registered++;
    return v;
}

struct Later;
template <class T> struct Meta {
    static inline unsigned long alignment = alignof(T);
};
unsigned long *alignment = &Meta<Later>::alignment;
struct Never;
Meta<Never> never_used;
struct Later {
    double d;
};

struct Two {
    int a, b;
};
template <class T> struct Registry {
    static inline int used = enter(3);
    static inline int unused = enter(4);
    struct Nested {
        static inline Two two{enter(5), 6};
        static inline int nested_unused = enter(7);
    };
    static inline int array[] = {1, 2, 3};
    static inline Registry *self = nullptr;
    int read()
    {
        return used;
    }
    int read_unused()
    {
        return unused;
    }
};
Registry<int> registry;

template <class T> struct Specialized {
    static inline T value = enter(5);
};
template <> int Specialized<int>::value = 9;

int main()
{
    if (*alignment != alignof(Later))
        return 1;
    if (registry.read() != 3 || Registry<int>::Nested::two.a != 5)
        return 2;
    if (sizeof(Registry<int>::array) != 3 * sizeof(int) ||
        Registry<long>::self != nullptr)
        return 3;
    if (Specialized<int>::value != 9)
        return 4;
    return registered == 2 ? 0 : 5;
}
