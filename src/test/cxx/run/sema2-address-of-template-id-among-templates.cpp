/* [over.over]/1, /3: the target chooses among the templates a template-id
   names, though its arguments are all of one of them.
   Boost.FunctionTypes' interface example */
struct Counter {
    int sum = 0;
    void add(int by) { sum += by; }
    void add(long by) { sum += static_cast<int>(by) * 10; }
    void clear() { sum = 0; }
};

template <class Pointer> struct Member {
    template <Pointer pointer> static void wrap(void *c)
    {
        (static_cast<Counter *>(c)->*pointer)();
    }
    template <Pointer pointer, class T> static void wrap(void *c, T argument)
    {
        (static_cast<Counter *>(c)->*pointer)(argument);
    }
};

struct Table {
    void (*add_int)(void *, int);
    void (*add_long)(void *, long);
    void (*clear)(void *);
};

template <class T>
constexpr Table table = {
    &Member<void (T::*)(int)>::template wrap<&T::add>,
    &Member<void (T::*)(long)>::template wrap<&T::add>,
    &Member<void (T::*)()>::template wrap<&T::clear>,
};

template <class T> int kind(void *) { return 1; }
template <class T, class U> int kind(void *, U) { return 2; }

int main()
{
    Counter c;
    table<Counter>.add_int(&c, 3);
    table<Counter>.add_long(&c, 4L);
    if (c.sum != 43)
        return 1;
    table<Counter>.clear(&c);
    if (c.sum != 0)
        return 2;
    int (*two)(void *, char) = &kind<int>;
    if (two(nullptr, 'a') != 2)
        return 3;
    /* no target: the one the arguments identify */
    auto one = &kind<int>;
    if (one(nullptr) != 1)
        return 4;
    /* nor is void one, or a type of no function */
    (void)&kind<int>;
    if (!static_cast<bool>(&kind<int>))
        return 5;
    return 0;
}
