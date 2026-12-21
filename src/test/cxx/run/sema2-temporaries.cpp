/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.type.conv] T(expression-list) of a class, its result
   object made by a constructor; [class.temporary] temporaries
   materialized for a member call and a reference parameter, destroyed at
   the end of their full-expression in reverse order, in a declaration's
   initializer, a mem-initializer and a return's operand.  Each case's
   constructions and destructions are traced as a hash */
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
    Logged() : id(9)
    {
        note(id);
    }
    Logged(int i) : id(i)
    {
        note(id);
    }
    Logged(int a, int b) : id(a * 10 + b)
    {
        note(id);
    }
    ~Logged()
    {
        note(-id);
    }
    int get()
    {
        note(100 + id);
        return id;
    }
};

int read(const Logged &l)
{
    note(200 + l.id);
    return l.id;
}

struct Holder {
    int value;
    Holder() : value(read(Logged(7)))
    {
        note(300);
    }
};

int returned()
{
    return read(Logged(8)) + 1;
}

unsigned discarded()
{
    Logged(1);
    Logged(2, 3);
    Logged();
    return take();
}

unsigned member_call()
{
    int v = Logged(4).get();
    note(v);
    return take();
}

unsigned arguments()
{
    int sum = read(Logged(5)) + read(Logged(6));
    note(sum);
    return take();
}

unsigned in_constructor()
{
    Holder h;
    note(h.value);
    return take();
}

unsigned in_return()
{
    int v = returned();
    note(v);
    return take();
}

int main()
{
    return (discarded() != 28368990u) +
           2 * (member_call() != 218988u) +
           4 * (arguments() != 1728231930u) +
           8 * (in_constructor() != 12633964u) +
           16 * (in_return() != 437977u);
}
