/* [impl.clang] trivial_abi: classes passed and returned as trivial ones,
   whose parameters the function called destroys; and the classes it does
   not apply to ([abi:calls]).  Every event is logged, so that the order
   and number of constructions and destructions must be clang's. */
#ifndef SHARED_H
#define SHARED_H

void event(const char *what, int id);
void *operator new(decltype(sizeof 0), void *p) noexcept;

#define TRIVIAL_ABI __attribute__((__trivial_abi__))
#define SPECIAL(N)                                                             \
    N(int id) : id(id) { event(#N, id); }                                      \
    N(const N &o) : id(o.id + 1) { event(#N " copy", id); }                    \
    N(N &&o) : id(o.id) { o.id = -1; event(#N " move", id); }                  \
    ~N() { event(#N " destroy", id); }

struct TRIVIAL_ABI Small {
    SPECIAL(Small)
    int id;
};

struct [[clang::trivial_abi]] Owner {
    Owner(int *p) : p(p) {}
    Owner(Owner &&o) : p(o.p) { o.p = nullptr; }
    ~Owner()
    {
        if (p)
            event("Owner destroy", *p);
    }
    int *p;
};

struct TRIVIAL_ABI Pair {
    SPECIAL(Pair)
    int id;
    long second = 2;
};

/* returned in memory and passed on the stack (x86-64) for its size */
struct TRIVIAL_ABI Large {
    SPECIAL(Large)
    int id;
    long rest[4] = {1, 2, 3, 4};
};

/* no attribute, but no copy constructor, move constructor or destructor of
   its own: passed as its member is */
struct Holder {
    Small s;
};

struct Derived : Small {
    Derived(int id) : Small(id) {}
};

struct Two {
    Small s[2];
};

/* its own destructor: by address, destroyed by the caller */
struct Own {
    Small s;
    ~Own() { event("Own destroy", s.id); }
};

/* dropped: a virtual function */
struct TRIVIAL_ABI Virtual {
    SPECIAL(Virtual)
    virtual int get() { return id; }
    int id;
};

struct Plain {
    SPECIAL(Plain)
    int id;
};

/* dropped: a member passed by address */
struct TRIVIAL_ABI HoldsPlain {
    Plain p;
    ~HoldsPlain() { event("HoldsPlain destroy", p.id); }
};

/* dropped likewise, with no special member of its own: passed as its member
   is, on the stack with bytes that nobody but the function called destroys */
struct TRIVIAL_ABI AsksPlain {
    Plain p;
    long second = 3;
};

struct HoldsAsksPlain {
    AsksPlain a;
};

/* applied or dropped per specialization */
template <class T> struct TRIVIAL_ABI Box {
    Box(int id) : value(id) {}
    Box(Box &&o) : value(static_cast<T &&>(o.value)) {}
    ~Box() { event("Box destroy", 0); }
    T value;
};

/* [abi:calls] without the attribute: move-only, trivially: registers */
struct MoveOnly {
    MoveOnly(int id) : id(id) {}
    MoveOnly(MoveOnly &&) = default;
    int id;
};

/* a move constructor of its own: by address, though its copy is trivial */
struct UserMove {
    UserMove(int id) : id(id) {}
    UserMove(UserMove &&o) : id(o.id + 10) {}
    int id;
};

int take_small(Small s);
int take_two_params(Small a, int between, Small b);
int take_pair(Pair p);
int take_large(Large l);
int take_holder(Holder h);
int take_derived(Derived d);
int take_two(Two t);
int take_own(Own o);
int take_virtual(Virtual v);
int take_holds_plain(HoldsPlain h);
int take_asks_plain(int before, AsksPlain a, int after);
int take_holds_asks_plain(HoldsAsksPlain h);
int take_box_int(Box<int> b);
int take_box_plain(Box<Plain> b);
int take_owner(Owner o);
int take_move_only(MoveOnly m);
int take_user_move(UserMove m);
int take_early(Small s, bool early);
int take_many(int a, int b, int c, int d, int e, Small s, Pair p, int f,
              Small t);

Small make_small(int id);
Pair make_pair(int id);
Large make_large(int id);
Holder make_holder(int id);
Owner make_owner(int *p);
MoveOnly make_move_only(int id);
Small pass_through(Small s);
Small named(int id);

struct Sink {
    Sink(Small s);
    int member(Small s, Pair p);
    virtual int dynamic(Small s);
    int kept;
};

using Taker = int (*)(Small);
Taker taker();

/* implemented by the caller's half */
int caller_takes(Small s);
Small caller_makes(int id);
Pair caller_takes_pair(Pair p);
int calls_back();

#endif
