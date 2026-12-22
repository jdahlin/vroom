/* diag-vxx-flags: -std=c++20 -fsema2 -fexceptions */
/* sema2: [except.spec]/4, an overriding function no laxer than the one it
   overrides, of a specialization and of a nested class too; a friend's
   exception specification is the function's, analysed with the class
   complete ([class.mem]/6); [conv.mem]/2 and [expr.static.cast]/12, no
   pointer to member via a virtual base; [dcl.constinit]/2 of an implicit
   constructor; __builtin_coro_promise's constants.  The errors are on the
   lines of clang's */
struct Throws {
    ~Throws() noexcept(false);
};
struct Base {
    virtual void f() noexcept;
    virtual ~Base();
};
struct Laxer : Base {
    void f();
};
struct Member : Base {
    Throws member;
};
struct Written : Base {
    ~Written() noexcept(false);
};
struct Early {
    virtual void f() noexcept;
};
template <class T> struct Dependent : Early {
    void f() noexcept(sizeof(T) == 1);
};
Dependent<char> as_strict;
Dependent<int> laxer;
struct Outer {
    struct Inner : Early {
        void f() noexcept(sizeof(later) == 1);
    };
    int later;
};

void strict(int) noexcept;
struct Friends {
    friend void strict(int);
    friend void strict(int) noexcept(sizeof(later) == 4);
    friend void strict(int) noexcept(sizeof(later) == 1);
    friend void Base::f();
    int later;
};

struct Shared {
    int x;
};
struct Derived : virtual Shared {
    int y;
};
int Derived::*down = &Shared::x;
int Shared::*up = static_cast<int Shared::*>(&Derived::y);
int inside = __builtin_offsetof(Derived, x);

struct Run {
    Run();
};
struct Holds {
    Run run;
};
constinit Holds holds;
constinit Holds several[2];

void *promise(void *frame, int alignment)
{
    return __builtin_coro_promise(frame, alignment, false);
}
