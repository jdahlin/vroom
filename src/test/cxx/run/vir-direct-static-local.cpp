// [stmt.dcl]/3, [basic.start.term]/3: block-scope statics with dynamic
// initialization or a destructor: initialized once, again after an
// exception, destroyed in reverse order.
extern "C" int printf(const char *, ...);

static int made;
int next()
{
    return ++made;
}

struct Noisy {
    int id;
    Noisy(int i) : id(i)
    {
        printf("make %d\n", id);
    }
    ~Noisy()
    {
        printf("destroy %d\n", id);
    }
};

struct Plain {
    int id = 5;
    ~Plain()
    {
        printf("destroy plain %d\n", id);
    }
};

struct Value {
    int a, b;
    Value(int x) : a(x), b(x * 2)
    {
    }
};

Value make_value(int x)
{
    return Value(x);
}

int scalar()
{
    static int once = next();
    return once;
}

int classes(int i)
{
    static Noisy first(i);
    static Plain plain;
    static Value built(next());
    static Value returned = make_value(next());
    return first.id + plain.id + built.b + returned.a;
}

void second()
{
    static Noisy later(next() + 100);
}

inline int shared()
{
    static int once = next() * 10;
    return once;
}

struct Guarded {
    ~Guarded()
    {
        printf("local gone\n");
    }
};

/* not inlined: a call in a static's initialization, with a local of a
   destructor live (the abort on a throw needs an unwinder, which this
   harness has not) */
__attribute__((noinline)) int may_throw(bool fail)
{
    if (fail)
        return -1;
    return next();
}

int retried(bool fail)
{
    Guarded local;
    static int once = may_throw(fail);
    return once;
}

int main()
{
    printf("%d %d\n", scalar(), scalar());
    printf("%d\n", classes(1));
    printf("%d\n", classes(2));
    second();
    second();
    printf("%d %d\n", shared(), shared());
    printf("%d\n", retried(false));
    printf("%d\n", retried(true));
}
