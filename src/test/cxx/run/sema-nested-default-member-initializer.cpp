// [class.default.ctor]/3.3, /3.4: a class with a default member initializer
// has no trivial default constructor, and neither has a class with such a
// member or base; also when the initializer stands before `= default` and the
// classes are nested in one whose definition is not complete yet
void *operator new(decltype(sizeof 0), void *place) noexcept { return place; }

struct Outer {
    struct Operand {
        int value = 7;
        Operand() = default;
    };
    struct Iterator {
        Operand operand;
        Iterator() = default;
    };
    struct Implicit {
        Operand operand;
    };
    struct Derived : Operand {
    };
};
struct Holder {
    Outer::Iterator start, end;
    Holder() {}
};

static_assert(!__is_trivially_constructible(Outer::Operand));
static_assert(!__is_trivially_constructible(Outer::Iterator));
static_assert(!__is_trivially_constructible(Outer::Implicit));
static_assert(!__is_trivially_constructible(Outer::Derived));
static_assert(__is_trivially_copyable(Outer::Iterator));

template <class T> int first()
{
    alignas(T) unsigned char bytes[sizeof(T)];
    for (unsigned char &byte : bytes)
        byte = 85;
    T *made = new (bytes) T;
    return *reinterpret_cast<int *>(made);
}

int main()
{
    if (first<Outer::Operand>() != 7)
        return 1;
    if (first<Outer::Iterator>() != 7)
        return 2;
    if (first<Outer::Implicit>() != 7)
        return 3;
    if (first<Outer::Derived>() != 7)
        return 4;
    if (first<Holder>() != 7)
        return 5;
    return 0;
}
