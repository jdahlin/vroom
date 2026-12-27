/* the second unit of sema2-destructors-where-defined.cpp */
template <int N> inline int gone = 0;
template <int N> struct Count {
    ~Count() { gone<N>++; }
};

/* constructor and destructor in the other unit */
struct Elsewhere {
    Count<2> member;
    Elsewhere();
    ~Elsewhere();
};
/* the constructor here, which destroys the member when it throws, the
   destructor in the other unit */
struct Split {
    Count<7> member;
    Split(bool fail);
    ~Split();
};

Elsewhere::Elsewhere() {}
Elsewhere::~Elsewhere() {}
Split::~Split() {}
