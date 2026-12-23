/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.new], [temp.dep.expr]/3: a new-expression with no initializer of the
   current instantiation calls each specialization's constructor */
int made = 0;

struct Counted {
    Counted();
};
Counted::Counted()
{
    made++;
}

struct Holder {
    Counted counted;
};

template <class T> struct Single : T {
    static Single *get()
    {
        Single *s = new Single;
        return s;
    }
};

int main()
{
    delete Single<Holder>::get();
    return made - 1;
}
