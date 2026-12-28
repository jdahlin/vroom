/* cxx-run-units: address-of-uncompleted-unit.cpp */
/*
 * address-of-uncompleted.cpp: [basic.def.odr] taking a function's address does not complete the classes it takes
 * and returns.  On WebAssembly a function has a type in the object, and this one's is not known here: that was an
 * error (Skia's SkDeserialProcs).
 */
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
using Make = Held<int> (*)(const void *, Held<long>);
using Member = Held<int> (Maker::*)(int);

int call(Make make, Member member, Maker &maker);

int main()
{
    Maker maker;
    if (call(Maker::make, &Maker::member, maker) != 42 + 45)
        return 1;
    return 0;
}
