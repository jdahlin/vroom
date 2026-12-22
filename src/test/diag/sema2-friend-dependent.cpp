/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.friend]: the friends a class template's arguments decide are those
   of each specialization, and no others; a specialization's
   hidden friend is found by argument-dependent lookup only */

struct Guest;
struct Other;
template <class T> class Room
{
    int key = 1;
    friend T;
    friend void greet(Room) {}
};
struct Guest {
    static int in(Room<Guest> &r) { return r.key; }
    static int out(Room<Other> &r) { return r.key; }
};

template <class T> class Safe;
template <class T> int crack(Safe<T> &);
template <class T> class Safe
{
    int key = 2;
    friend int crack<>(Safe &);
};
template <class T> int crack(Safe<T> &s) { return s.key; }
int crack(Safe<int> &s) { return s.key; }

struct Opener {
    static int open(void *);
    static int force(void *);
};
template <class T> class Locked
{
    int key = 3;
    friend int T::open(void *);
};
int Opener::open(void *p) { return static_cast<Locked<Opener> *>(p)->key; }
int Opener::force(void *p) { return static_cast<Locked<Opener> *>(p)->key; }

template <class A, class B> concept Same = __is_same(A, B);
template <class T> struct Picky {
    int v = 1;
    template <class U>
        requires Same<T, U>
    friend int only(Picky, U) { return 1; }
};
struct Twice {
    friend void same() {}
    friend void same() {}
};

void use()
{
    only(Picky<int>(), 'c');
    Room<Guest> r;
    greet(r);
    void (*named)(Room<Guest>) = greet;
}
