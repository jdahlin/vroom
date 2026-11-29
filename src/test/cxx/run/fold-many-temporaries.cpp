/* A fold creating a few hundred temporaries with virtual destructors, in
   one full-expression ([expr.prim.fold], [class.temporary]/4): each is
   destroyed once.  vcc said "too many cleanup variables in scope". */
static int alive;
static int destroyed;

struct base {
    int value;
    explicit base(int v) : value(v) { alive++; }
    base(const base &o) : value(o.value) { alive++; }
    virtual ~base()
    {
        alive--;
        destroyed++;
    }
};

template <int N> struct derived : base {
    derived() : base(N) {}
};

template <class T, T... I> struct sequence {};

template <int N> using numbers = __make_integer_seq<sequence, int, N>;

template <int... I> int sum(sequence<int, I...>)
{
    return (derived<I % 8>().value + ... + 0);
}

int main()
{
    int total = sum(numbers<1200>());
    return total != 4200 || alive != 0 || destroyed != 1200;
}
