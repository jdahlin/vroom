/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.local]: classes of blocks: their members, scopes, linkage and the
   names of the enclosing function they may use */
extern "C" int printf(const char *, ...);

static int failures;
static void check(int line, int got, int want)
{
    if (got == want)
        return;
    printf("line %d: %d, not %d\n", line, got, want);
    failures++;
}
#define CHECK(got, want) check(__LINE__, got, want)

/* members, constructors and a destructor */
static int members(int x)
{
    static int destroyed;
    struct Counter {
        int count;
        Counter(int from) : count(from) {}
        ~Counter() { destroyed += count; }
        int next() { return ++count; }
        static int twice(int n) { return n * 2; }
        int later() { return after(); }
        int after() { return count + 100; }
    };
    {
        Counter c(x);
        CHECK(c.next(), x + 1);
        CHECK(Counter::twice(x), x * 2);
        CHECK(c.later(), x + 101);
    }
    return destroyed;
}

/* [class.local]/1: static variables, enumerators, typedef-names and
   constants of the function; sizeof of an automatic one */
static int enclosing(int parameter)
{
    static int calls = 5;
    enum Colour { red, green = 7 };
    typedef short Small;
    const int limit = 30;
    constexpr int step = 4;
    struct Uses {
        Small small;
        int member = limit;
        int sum() { return calls + green + limit + step; }
        int size() { return sizeof(parameter) == sizeof(int); }
        int until(int n)
        {
            int rounds = 0;
            for (int i = 0; i < n; i += step)
                rounds++;
            return rounds;
        }
    };
    Uses u{3};
    CHECK(u.small + u.member, 33);
    CHECK(u.size(), 1);
    CHECK(u.until(10), 3);
    calls++;
    return u.sum();
}

/* one name, a class in each block; the outer one again after them */
static int blocks()
{
    int sum = 0;
    struct A {
        int f() { return 1; }
    };
    {
        struct A {
            int f() { return 10; }
        };
        sum += A().f();
    }
    {
        struct A {
            int f() { return 100; }
        };
        sum += A().f();
    }
    return sum + A().f();
}

/* virtual functions, a derived class, a nested class and one of a member's
   block */
static int hierarchy(int which)
{
    struct Shape {
        virtual int area() { return 0; }
        virtual ~Shape() {}
    };
    struct Square : Shape {
        int side;
        Square(int s) : side(s) {}
        int area() override { return side * side; }
        struct Corner {
            int angle() { return 90; }
        };
        int corner()
        {
            struct Half {
                int of(int n) { return n / 2; }
            };
            return Half().of(Corner().angle());
        }
    };
    Shape plain;
    Square square(6);
    Shape *shapes[2] = {&plain, &square};
    CHECK(square.corner(), 45);
    return shapes[which]->area();
}

/* [class.local]/1: "the same access to names outside the function as does
   the enclosing function" */
class Owner {
    int secret = 12;
    static int hidden() { return 13; }

  public:
    int peek()
    {
        struct Reader {
            Owner *of;
            int read() { return of->secret + hidden(); }
        };
        return Reader{this}.read();
    }
};

/* [class.friend]/11: a class of the block befriended before it is
   declared */
static int befriended()
{
    class Safe {
        friend class Thief;
        int gold = 9;
    };
    class Thief {
      public:
        int steal(Safe &s) { return s.gold; }
    };
    Safe s;
    return Thief().steal(s);
}

/* a class of an inline function is one class in the program, returned
   through auto; one of a constexpr function used in a constant */
inline auto made(int x)
{
    struct Result {
        int value;
        int plus(int y) { return value + y; }
    };
    return Result{x};
}
constexpr int constant(int x)
{
    struct Pair {
        int first, second;
        constexpr int sum() const { return first + second; }
        bool operator==(const Pair &) const = default;
    };
    if (Pair{x, 1} == Pair{x, 2})
        return 0;
    return Pair{x, 1}.sum();
}
static_assert(constant(4) == 5);

/* unnamed classes, a union, and a class of a condition's block */
static int unnamed(int n)
{
    struct {
        int a;
        int get() { return a; }
    } one{n};
    typedef struct {
        int b;
        int get() { return b * 2; }
    } Two;
    union Either {
        int i;
        char c;
    };
    Two two{n};
    Either either{n};
    if (struct Flag {
            int on;
            operator bool() { return on; }
        } flag{n};
        flag)
        return one.get() + two.get() + either.i;
    return 0;
}

int main()
{
    CHECK(members(5), 6);
    CHECK(enclosing(0), 47);
    CHECK(blocks(), 111);
    CHECK(hierarchy(0), 0);
    CHECK(hierarchy(1), 36);
    CHECK(Owner().peek(), 25);
    CHECK(befriended(), 9);
    CHECK(made(3).plus(4), 7);
    CHECK(constant(6), 7);
    CHECK(unnamed(5), 20);
    if (failures)
        return 1;
    return 0;
}
