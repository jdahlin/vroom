/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.dtor] destructors declared in and out of their class,
   called as blocks end and functions return, in reverse order; members'
   and bases' destructors after the body ([class.dtor]/13), implicit ones
   ([class.dtor]/11);
   [class.copy.ctor] a declared copy constructor chosen by overload
   resolution.  Each case's calls are traced as a hash */
unsigned trace;

void note(int what)
{
    trace = trace * 31u + static_cast<unsigned>(what);
}

unsigned take()
{
    unsigned seen = trace;
    trace = 0;
    return seen;
}

struct Logged {
    int id;
    Logged(int i) : id(i)
    {
        note(id);
    }
    Logged(const Logged &other) : id(other.id + 100)
    {
        note(id);
    }
    ~Logged();
};

Logged::~Logged()
{
    note(-id);
}

struct Pair {
    Logged first;
    Logged second;
    Pair() : first(1), second(2)
    {
    }
};

struct Derived : Logged {
    Logged member;
    Derived() : Logged(3), member(4)
    {
    }
    ~Derived()
    {
        note(-40);
    }
};

struct Quiet {
    Quiet()
    {
        note(5);
    }
    ~Quiet()
    {
        note(-5);
    }
};

/* an implicit default constructor and destructor: its members' */
struct Holder {
    int x;
    Quiet held;
};

int inner_return()
{
    Logged a(6);
    {
        Logged b(7);
        return 2;
    }
}

unsigned copied()
{
    {
        Logged a(1);
        Logged b(a);
        Logged c = b;
    }
    return take();
}

unsigned members()
{
    {
        Pair p;
    }
    return take();
}

unsigned bases()
{
    {
        Derived d;
    }
    return take();
}

unsigned implicit()
{
    {
        Holder h;
        h.x = 0;
    }
    return take();
}

unsigned returned()
{
    inner_return();
    return take();
}

int main()
{
    return (copied() != 127696470u) + 2 * (members() != 31650u) +
           4 * (bases() != 2851160u) + 8 * (implicit() != 150u) +
           16 * (returned() != 185250u);
}
