/* [temp.deduct.call]/10: an argument that does not convert to a parameter of
   a non-dependent type, by a user-defined conversion too, ends deduction
   before the other parameters' types are formed (Boost.Asio's queries, whose
   traits ask for the candidate itself) */
template <class T> struct Broken {
    using type = typename T::none;
};
struct Mapping {
    Mapping(int *)
    {
    }
};
struct Other {
};
template <class T> int chosen(T, Mapping, typename Broken<T>::type * = 0)
{
    return 1;
}
int chosen(...)
{
    return 2;
}
template <class T> typename Broken<T>::type returned(T, const Mapping &);
int returned(...)
{
    return 3;
}
struct Class {
    int from;
    template <class T>
    Class(T, Mapping, typename Broken<T>::type * = 0) : from(1)
    {
    }
    Class(int, Other) : from(4)
    {
    }
    template <class T> int member(T, Mapping &&, typename Broken<T>::type *);
    int member(...)
    {
        return 5;
    }
};

/* the trait asks for the candidate itself */
template <class T> struct Answers;
struct Property {
    struct Convertible {
        constexpr Convertible(Property)
        {
        }
    };
    template <class T>
    friend int query(const T &, Convertible,
                     decltype(sizeof(Answers<T>)) * = 0)
    {
        return 6;
    }
};
struct Thread {
    operator Property() const;
};
template <class T> T &&declared();
template <class T, class = void> struct Queries {
    static constexpr bool value = false;
};
template <class T>
struct Queries<T, decltype((void)query(declared<T>(), declared<Thread>()))> {
    static constexpr bool value = true;
};
template <class T> struct Answers : Queries<T> {
};
template <class P> struct Executor : P {
};

int main()
{
    if (chosen(1, Other()) != 2)
        return 1;
    if (returned(1, Other()) != 3)
        return 2;
    if (Class(1, Other()).from != 4)
        return 3;
    if (Class(1, Other()).member(1, Other(), 0) != 5)
        return 4;
    if (Answers<Executor<Property>>::value)
        return 5;
    return query(Executor<Property>(), Property()) != 6;
}
