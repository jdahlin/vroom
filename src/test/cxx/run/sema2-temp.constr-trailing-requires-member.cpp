/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [dcl.decl]/4, [temp.constr.decl]/3: trailing requires-clauses of the
   members and friends of class templates: overloads by constraint, more
   constrained ones chosen, special members left out of eligibility */
extern "C" int printf(const char *, ...);

template <class T> concept Small = sizeof(T) <= 2;
template <class T> concept Tiny = Small<T> && sizeof(T) == 1;
template <class T> concept Trivial = __is_trivially_copyable(T);

template <class T> struct Box {
    T value;
    int size() requires Small<T>;
    int size() requires Tiny<T> { return 1; }
    int size() { return 100; }
    static int kind(int) requires (sizeof(T) == 4) { return 4; }
    static int kind(int) requires (sizeof(T) != 4) { return 0; }
    int call() { return size() + kind(0); }
    int only() requires requires(T t) { t.member; } { return value.member; }
    template <class U> int both(U) requires Small<T> && Small<U> { return 2; }
    template <class U> int both(U) { return 3; }
    friend int peek(const Box &b) requires Small<T> { return 10; }
    friend int peek(const Box &b) requires (!Small<T>) { return 20; }
    bool operator==(const Box &) const requires Small<T> { return true; }
    Box *operator->() requires Small<T> { return this; }
};
template <class T> int Box<T>::size() requires Small<T> { return 2; }

struct Loud {
    int member = 7;
    Loud() {}
    Loud(const Loud &) { printf("copy\n"); }
    ~Loud() { printf("destroy\n"); }
};

template <class T> union Storage {
    char none;
    T value;
    Storage() : none() {}
    Storage(const Storage &) requires Trivial<T> = default;
    Storage(const Storage &) { printf("storage copy\n"); }
    ~Storage() requires Trivial<T> = default;
    ~Storage() { printf("storage destroy\n"); }
};

template <class T> struct Made {
    int how;
    Made() requires Small<T> : how(1) {}
    Made() requires (!Small<T>) : how(2) {}
    explicit Made(int) requires Tiny<T> : how(3) {}
    Made(long) : how(4) {}
};

template <class T> concept HasOnly = requires(Box<T> b) { b.only(); };
template <class T> concept HasEqual = requires(Box<T> b) { b == b; };

static_assert(__is_trivially_copyable(Storage<int>));
static_assert(!__is_trivially_copyable(Storage<Loud>));
static_assert(HasOnly<Loud> && !HasOnly<int>);
static_assert(HasEqual<char> && !HasEqual<int>);

int main()
{
    Box<char> c{'a'};
    Box<short> s{5};
    Box<int> i{6};
    printf("%d %d %d\n", c.size(), s.size(), i.size());
    printf("%d %d %d\n", c.call(), s.call(), i.call());
    printf("%d %d\n", c.both('a'), c.both(1));
    printf("%d %d\n", peek(s), peek(i));
    printf("%d %d\n", c == c, c->size());
    int (Box<short>::*p)() = &Box<short>::size;
    int (Box<char>::*q)() = &Box<char>::size;
    printf("%d %d\n", (s.*p)(), (c.*q)());
    Storage<int> a;
    Storage<int> b = a;
    Storage<Loud> l;
    Storage<Loud> m = l;
    Box<Loud> loud{};
    printf("%d\n", loud.only());
    printf("%d %d %d %d\n", Made<char>().how, Made<int>().how,
           Made<char>(1).how, Made<int>(1).how);
}
