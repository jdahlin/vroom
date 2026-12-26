/* vtest-expect exit=0
   [over.match.best]/2: a constructor template inherited with a using-declaration
   and the class's own: both are templates, and the more specialized or the
   derived class's is chosen however often the inherited one was specialized
   before */
struct Runner {
    int id;
};
struct Base {
    int by = 0;
    int count = 0;
    Base() {}
    template <class... A> explicit Base(Runner, A &&...) : by(1), count(sizeof...(A)) {}
};
struct Own : Base {
    using Base::Base;
    template <class... A> explicit Own(Runner, A &&...)
    {
        by = 2;
        count = sizeof...(A);
    }
};
struct Inherits : Base {
    using Base::Base;
};
template <class T> int chosen(Runner r)
{
    T object(r);
    return object.by * 10 + object.count;
}
int main()
{
    Runner r{1};
    Own first(r);
    Own second(r);
    Own with_more(r, 1, 2);
    Inherits inherited(r);
    Inherits inherited_more(r, 1);
    if (first.by != 2 || first.count != 0)
        return 1;
    if (second.by != 2)
        return 2;
    if (with_more.by != 2 || with_more.count != 2)
        return 3;
    if (inherited.by != 1 || inherited.count != 0)
        return 4;
    if (inherited_more.by != 1 || inherited_more.count != 1)
        return 5;
    if (chosen<Own>(r) != 20 || chosen<Inherits>(r) != 10)
        return 6;
    return 0;
}
