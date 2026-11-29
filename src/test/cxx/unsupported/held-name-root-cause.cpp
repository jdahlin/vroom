/* A name a refused class declaration holds: the error is where the use is,
   and a note gives what the class was refused for.  A base-of trait on that
   class says the same ([meta.rel]). */
template <class T> bool same(T *p) { return *p == *p; }
struct B {};
struct K;
using A = K;
bool f(K *k) { return same(k); }
struct K {
    int x[sizeof((_Complex double){})];
    bool operator==(const K &) const;
};
