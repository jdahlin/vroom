/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.abstract]/2, /3: no object, member, array element, or parameter or
   return type of a function being defined is of abstract class type */
struct A {
    virtual void f() = 0;
};
struct Member {
    A m;
    static A s;
    A two[2];
};
A row[2];
extern A elsewhere;
typedef A Three[3];
A (*to_row)[2];
A returned() { while (true) ; }
void taken(A) {}
struct Self {
    virtual void f() = 0;
    static Self s;
    Self g() { return *this; }
};
template <class T> struct Holds {
    T t;
};
Holds<A> holds;
template <class T> void never_used(A) {}
template <class T> void used(T) {}
void use(A &a) { used<A>(a); }

/* a declaration that is no definition, pointers and references */
A declared(A);
void deleted(A) = delete;
struct Fine {
    A declares(A);
    A *p;
    A &r;
    A *many[2];
};
template <class T> int elements(T (*)[2]);
template <class T> char elements(...);
static_assert(sizeof(elements<A>(0)) == 1);
