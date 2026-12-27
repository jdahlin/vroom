/* [expr.const]/10, [conv.mem]/2: a converted constant expression has no
   conversion of a base's pointer to member to the derived class's, so a
   detector of a member finds a class's own only (Boost.Contract) */
struct Base {
    int check() const
    {
        return 1;
    }
    int data = 0;
};
struct Inherits : Base {
};
struct Declares : Base {
    int check() const
    {
        return 2;
    }
    int data = 0;
};

template <class T, T> struct Same;

template <class C> char has_check(Same<int (C::*)() const, &C::check> *);
template <class C> long has_check(...);
template <class C> char has_data(Same<int C::*, &C::data> *);
template <class C> long has_data(...);

/* (an explicit conversion is one) */
template <int Inherits::*Member> int read(const Inherits &of)
{
    return of.*Member;
}

int main()
{
    if (sizeof(has_check<Base>(0)) != 1 || sizeof(has_data<Base>(0)) != 1)
        return 1;
    if (sizeof(has_check<Declares>(0)) != 1 ||
        sizeof(has_data<Declares>(0)) != 1)
        return 2;
    if (sizeof(has_check<Inherits>(0)) == 1 ||
        sizeof(has_data<Inherits>(0)) == 1)
        return 3;
    Inherits object;
    object.data = 7;
    return read<static_cast<int Inherits::*>(&Base::data)>(object) != 7;
}
