// [temp.inst]/2: instantiating a class template specialization does not
// instantiate its member class even when an out-of-class member function
// template definition of that member class is in scope; when the member class
// is used, the out-of-class member function template is attached.

template <class T> struct Incomplete;

struct Ok {};
template <> struct Incomplete<Ok> {
    using Label = int;
};

struct Unused {};

template <class T> struct Outer {
    struct Inner {
        using Label = typename Incomplete<T>::Label;
        template <class U> Label f(U u);
    };
    int x = 1;
};

template <class T>
template <class U>
typename Outer<T>::Inner::Label Outer<T>::Inner::f(U u) {
    return static_cast<Label>(u);
}

int main() {
    Outer<Unused> a;
    Outer<Ok>::Inner b;
    if (a.x != 1 || b.f(7) != 7)
        return 1;
    return 0;
}
