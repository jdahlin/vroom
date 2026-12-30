/* [expr.dynamic.cast]/3: the result of a cast to a reference to a base class is
   of the type written, cv-qualifiers included: a const overload is called (GCC's
   dyncast1.C) */
// std: c++20
struct Base {
    int which()
    {
        return 1;
    }
    int which() const
    {
        return 2;
    }
};
struct Derived : Base {
};

int main()
{
    Derived d;
    if (dynamic_cast<const Base &>(d).which() != 2)
        return 1;
    if (dynamic_cast<const Derived &>(d).which() != 2)
        return 2;
    if (dynamic_cast<const Base *>(&d)->which() != 2)
        return 3;
    return dynamic_cast<Base &>(d).which() == 1 ? 0 : 4;
}
