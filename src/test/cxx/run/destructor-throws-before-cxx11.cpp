//% flags -std=c++98 -fexceptions
/* [diff.cpp03.class]/2: before C++11 a user-declared destructor has no
   implicit exception specification: it may throw, defined in its class or
   outside, of a template, a base or a member. */
struct Inside {
    ~Inside()
    {
        throw 1;
    }
};
struct Outside {
    ~Outside();
};
Outside::~Outside()
{
    throw 2;
}
template <class T> struct Templated {
    ~Templated()
    {
        throw T(3);
    }
};
template <class T> struct TemplatedOutside {
    ~TemplatedOutside();
};
template <class T> TemplatedOutside<T>::~TemplatedOutside()
{
    throw T(4);
}
struct Holder {
    Outside member;
};
struct Quiet {
    ~Quiet() throw()
    {
    }
};
struct Holding : Quiet {
    Outside member;
    ~Holding()
    {
    }
};

template <class T> int caught()
{
    try {
        T object;
        (void)object;
    } catch (int thrown) {
        return thrown;
    }
    return 0;
}

int main()
{
    if (caught<Inside>() != 1)
        return 1;
    if (caught<Outside>() != 2)
        return 2;
    if (caught<Templated<int> >() != 3)
        return 3;
    if (caught<TemplatedOutside<int> >() != 4)
        return 4;
    if (caught<Holder>() != 2 || caught<Holding>() != 2)
        return 5;
    if (caught<Quiet>() != 0)
        return 6;
    return 0;
}
