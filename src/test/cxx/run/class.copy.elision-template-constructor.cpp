// [class.copy.elision]/3: a returned local is first an rvalue, which a
// constructor template takes where the copy constructor is deleted.
template <class T> struct Array {
    static Array make() {
        Array a;
        a.value = 3;
        return a;
    }
    Array() = default;
    Array(const Array &) = delete;
    template <class U> Array(Array<U> &&other) : value(other.value + 1) {}
    int value = 0;
};

// the copy constructor where no template takes the rvalue
struct Copied {
    int value = 0;
    Copied() = default;
    Copied(const Copied &other) : value(other.value + 10) {}
    template <class U> Copied(U *) : value(-1) {}
};

Copied copied() {
    Copied c;
    if (c.value)
        return Copied();
    return c;
}

int main() {
    if (Array<int>::make().value != 4)
        return 1;
    int v = copied().value;
    return v != 10;
}
