/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
// [dcl.link]/5, [class.mem]/5, /20, /21, [class.friend], [class.nest]/3:
// declarations that conflict with an earlier one.
void linked();
extern "C" void in_c() { void linked(); }
void block() { void later(); }
extern "C" void later();
extern "C" {
void taken(int);
void taken(float);
}
struct Data {
    int i;
};
struct Left : Data {};
struct Right : Data {};
struct Uses : virtual Left, virtual Right {
    using Left::i;
    using Left::i;
};
struct Named {
    static int Named;
};
struct Constructed {
    int Constructed;
    Constructed();
};
struct Returning {
    void Returning();
};
struct Twice {
    struct X;
    typedef X X;
    typedef X X;
    struct Z;
    struct Twice::Z {};
};
namespace M {
void befriended();
}
namespace U {
using M::befriended;
typedef int type;
struct F {
    friend void befriended();
    friend void type(F &);
    friend void *operator new(decltype(sizeof 0), F);
    friend void defaulted(int, int = 0) {}
};
void defaulted(int, int);
} // namespace U
struct Freed {
    static void *operator new(decltype(sizeof 0), decltype(sizeof 0));
    static void operator delete(void *, decltype(sizeof 0));
} *freed = new (0) Freed;
