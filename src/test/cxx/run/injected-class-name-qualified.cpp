// [class.pre]/2, [class.qual]/2: the injected-class-name is a member of its
// class and of the classes derived from it; before :: it names the class.
struct Outer {
    struct Display {
        static const char Executed = 'e';
        enum Kind { A = 3 };
    };
};
struct Base {
    static const int value = 7;
};
struct Derived : Base {
};

int main()
{
    if (Outer::Display::Display::Executed != 'e')
        return 1;
    if (Outer::Display::Display::Display::A != 3)
        return 2;
    if (Derived::Base::value != 7)
        return 3;
    if (Derived::Derived::Base::value != 7)
        return 4;
    return 0;
}
