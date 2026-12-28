// address-of-uncompleted-unit.cpp: the functions address-of-uncompleted.cpp names, and their caller.
template <class T> struct Held {
    T value;
    Held(T given) : value(given) {}
    ~Held() { value = T(); }
};
struct Maker {
    static Held<int> make(const void *from, Held<long> by);
    Held<int> member(int by);
    int base = 40;
};

Held<int> Maker::make(const void *from, Held<long> by)
{
    return *static_cast<const int *>(from) + static_cast<int>(by.value);
}
Held<int> Maker::member(int by)
{
    return base + by;
}

int call(Held<int> (*make)(const void *, Held<long>), Held<int> (Maker::*member)(int), Maker &maker)
{
    int from = 40;
    return make(&from, 2L).value + (maker.*member)(5).value;
}
