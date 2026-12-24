/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:vague-vtable]: the key function is the first "not inline at
   the point of class definition": one declared inline after the class still
   is, and its unit has the virtual table, weak, used here or not */
struct Unused {
    virtual void f();
    virtual void g();
};
inline void Unused::f() {}

struct Defined {
    virtual void f();
    virtual void g();
};
inline void Defined::f() {}
void Defined::g() {}

struct V {
    int v = 0;
};
struct Used : virtual V {
    virtual int f();
    virtual int g();
};
inline int Used::f() { return 4; }
int Used::g() { return 5; }

struct Destroyed {
    virtual ~Destroyed();
    virtual void g();
};
inline Destroyed::~Destroyed() = default;
void Destroyed::g() {}

/* (inline at the class: g is the key function) */
struct Second {
    inline virtual void f();
    virtual void g();
};
void Second::f() {}
void Second::g() {}

template <class T> struct Specialized;
template <> struct Specialized<int> {
    virtual void f();
    virtual void g();
};
inline void Specialized<int>::f() {}
void Specialized<int>::g() {}

void Unused::g() {}

int main()
{
    Used object;
    Used *volatile p = &object;
    return p->f() + p->g() - 9;
}
